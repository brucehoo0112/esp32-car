import 'dart:async';
import 'dart:io';
import 'package:flutter/foundation.dart';
import '../models/telemetry.dart';

enum StreamStatus {
  waiting,
  streaming,
  noCamera,
}

/// 纯 Dart MJPEG 字节流分帧器（0xFF 0xD8 ~ 0xFF 0xD9），带 512KB 上限保护
class MjpegFrameParser {
  static const int maxBufferBytes = 512 * 1024;
  final List<int> _buffer = <int>[];

  List<Uint8List> addBytes(List<int> chunk) {
    final frames = <Uint8List>[];
    _buffer.addAll(chunk);

    while (true) {
      final start = _findMarker(_buffer, 0, 0xFF, 0xD8);
      if (start < 0) {
        if (_buffer.length > maxBufferBytes) {
          _buffer.clear();
        }
        break;
      }
      if (start > 0) {
        _buffer.removeRange(0, start);
      }

      final end = _findMarker(_buffer, 2, 0xFF, 0xD9);
      if (end < 0) {
        if (_buffer.length > maxBufferBytes) {
          _buffer.clear();
        }
        break;
      }

      final frameEnd = end + 2;
      frames.add(Uint8List.fromList(_buffer.sublist(0, frameEnd)));
      _buffer.removeRange(0, frameEnd);
    }
    return frames;
  }

  void clear() => _buffer.clear();

  static int _findMarker(List<int> data, int from, int b0, int b1) {
    final limit = data.length - 1;
    for (int i = from; i < limit; i++) {
      if (data[i] == b0 && data[i + 1] == b1) {
        return i;
      }
    }
    return -1;
  }
}

class MjpegStreamService {
  MjpegStreamService({this.streamHost = ProtocolCodec.streamIp});

  final String streamHost;
  final ValueNotifier<Uint8List?> currentFrame = ValueNotifier<Uint8List?>(null);
  final ValueNotifier<StreamStatus> status =
      ValueNotifier<StreamStatus>(StreamStatus.waiting);

  final MjpegFrameParser _parser = MjpegFrameParser();
  HttpClient? _client;
  StreamSubscription<List<int>>? _sub;
  InternetAddress? _localIp;
  Completer<void>? _wakeCompleter;
  int _consecutiveFailures = 0;
  bool _running = false;
  bool _paused = false;
  bool _disposed = false;

  static Duration computeRetryDelay(int consecutiveFailures,
      {bool isNoCamera = false}) {
    final effectiveCount = consecutiveFailures < 1 ? 1 : consecutiveFailures;
    final shift = (effectiveCount - 1).clamp(0, 3);
    final seconds = (5 << shift).clamp(5, 30);
    return Duration(seconds: seconds);
  }

  void start() {
    if (_running || _disposed) return;
    _running = true;
    _paused = false;
    _loop();
  }

  void pause() {
    if (_disposed || _paused) return;
    _paused = true;
    _abortCurrent();
    _setStandby(StreamStatus.waiting);
    _wake();
  }

  void resume() {
    if (_disposed || !_paused) return;
    _paused = false;
    _consecutiveFailures = 0;
    _wake();
    if (!_running) {
      start();
    }
  }

  void updateLocalIp(String? ip) {
    final parsed = (ip == null || ip.isEmpty) ? null : InternetAddress(ip);
    if (_localIp?.address != parsed?.address) {
      _localIp = parsed;
      _consecutiveFailures = 0;
      _abortCurrent();
      _wake();
    }
  }

  void _wake() {
    final c = _wakeCompleter;
    if (c != null && !c.isCompleted) {
      c.complete();
    }
  }

  Future<void> _sleepInterruptible(Duration duration) async {
    final c = Completer<void>();
    _wakeCompleter = c;
    final timer = Timer(duration, () {
      if (!c.isCompleted) c.complete();
    });
    await c.future;
    timer.cancel();
    if (identical(_wakeCompleter, c)) {
      _wakeCompleter = null;
    }
  }

  Future<void> _loop() async {
    while (_running && !_disposed) {
      if (_paused) {
        await _sleepInterruptible(const Duration(seconds: 60));
        continue;
      }

      final localIp = _localIp;
      if (localIp == null) {
        _setStandby(StreamStatus.waiting);
        await _sleepInterruptible(const Duration(seconds: 2));
        continue;
      }

      var isNoCamera = false;
      try {
        _client = HttpClient()
          ..connectionTimeout = const Duration(seconds: 3)
          ..connectionFactory = (Uri uri, String? proxyHost, int? proxyPort) {
            return Socket.startConnect(
              uri.host,
              uri.port,
              sourceAddress: localIp,
            );
          };

        final req = await _client!
            .getUrl(Uri.parse(
                'http://$streamHost:${ProtocolCodec.streamPort}/stream'))
            .timeout(const Duration(seconds: 3));
        final resp = await req.close().timeout(const Duration(seconds: 3));

        if (resp.statusCode == 503) {
          isNoCamera = true;
          _consecutiveFailures++;
          _setStandby(StreamStatus.noCamera);
        } else if (resp.statusCode != 200) {
          _consecutiveFailures++;
          _setStandby(StreamStatus.waiting);
        } else {
          _parser.clear();
          final completer = Completer<void>();
          _sub = resp.listen(
            (chunk) {
              final frames = _parser.addBytes(chunk);
              if (frames.isNotEmpty) {
                _consecutiveFailures = 0;
                currentFrame.value = frames.last;
                if (status.value != StreamStatus.streaming) {
                  status.value = StreamStatus.streaming;
                }
              }
            },
            onError: (_) {
              if (!completer.isCompleted) completer.complete();
            },
            onDone: () {
              if (!completer.isCompleted) completer.complete();
            },
            cancelOnError: true,
          );
          await completer.future;
          if (!_paused) {
            _consecutiveFailures++;
          }
          _setStandby(StreamStatus.waiting);
        }
      } catch (_) {
        if (!_paused) {
          _consecutiveFailures++;
        }
        _setStandby(StreamStatus.waiting);
      } finally {
        _abortCurrent();
      }

      if (_running && !_disposed && !_paused && _localIp != null) {
        final retryDelay = computeRetryDelay(
          _consecutiveFailures,
          isNoCamera: isNoCamera,
        );
        await _sleepInterruptible(retryDelay);
      }
    }
  }

  void _setStandby(StreamStatus s) {
    if (_disposed) return;
    if (currentFrame.value != null) {
      currentFrame.value = null;
    }
    if (status.value != s) {
      status.value = s;
    }
  }

  void _abortCurrent() {
    _sub?.cancel();
    _sub = null;
    _client?.close(force: true);
    _client = null;
    _parser.clear();
  }

  void dispose() {
    _disposed = true;
    _running = false;
    _abortCurrent();
    _wake();
    currentFrame.dispose();
    status.dispose();
  }
}
