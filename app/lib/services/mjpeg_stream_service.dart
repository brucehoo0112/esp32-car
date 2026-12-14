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
  final ValueNotifier<Uint8List?> currentFrame = ValueNotifier<Uint8List?>(null);
  final ValueNotifier<StreamStatus> status =
      ValueNotifier<StreamStatus>(StreamStatus.waiting);

  final MjpegFrameParser _parser = MjpegFrameParser();
  HttpClient? _client;
  StreamSubscription<List<int>>? _sub;
  InternetAddress? _localIp;
  bool _running = false;
  bool _disposed = false;

  void start() {
    if (_running || _disposed) return;
    _running = true;
    _loop();
  }

  void updateLocalIp(String? ip) {
    final parsed = (ip == null || ip.isEmpty) ? null : InternetAddress(ip);
    if (_localIp?.address != parsed?.address) {
      _localIp = parsed;
      _abortCurrent();
    }
  }

  Future<void> _loop() async {
    while (_running && !_disposed) {
      final localIp = _localIp;
      if (localIp == null) {
        _setStandby(StreamStatus.waiting);
        await Future<void>.delayed(const Duration(seconds: 1));
        continue;
      }

      Duration retryDelay = const Duration(milliseconds: 1500);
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
                'http://${ProtocolCodec.targetIp}:${ProtocolCodec.streamPort}/stream'))
            .timeout(const Duration(seconds: 3));
        final resp = await req.close().timeout(const Duration(seconds: 3));

        if (resp.statusCode == 503) {
          _setStandby(StreamStatus.noCamera);
          retryDelay = const Duration(seconds: 5);
        } else if (resp.statusCode != 200) {
          _setStandby(StreamStatus.waiting);
        } else {
          _parser.clear();
          final completer = Completer<void>();
          _sub = resp.listen(
            (chunk) {
              final frames = _parser.addBytes(chunk);
              if (frames.isNotEmpty) {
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
          _setStandby(StreamStatus.waiting);
        }
      } catch (_) {
        _setStandby(StreamStatus.waiting);
      } finally {
        _abortCurrent();
      }

      if (_running && !_disposed) {
        await Future<void>.delayed(retryDelay);
      }
    }
  }

  void _setStandby(StreamStatus s) {
    if (_disposed) return;
    currentFrame.value = null;
    status.value = s;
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
    currentFrame.dispose();
    status.dispose();
  }
}
