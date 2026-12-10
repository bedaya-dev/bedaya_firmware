// ESP USB monitor: shows live whether the board's USB-serial chip is on
// the bus, and how stable the link is. Made for repairing (soldering) the
// board's USB port: watch it while you wiggle the cable.
//
// Two sources, no root needed (the user is in the `adm` group):
//   * /sys/bus/usb/devices, polled every 250 ms: is the chip there now?
//   * `journalctl -k -f`: every connect, disconnect and USB error (-71...)
//     from the kernel, even blips too short for the polling to see.
//
// Run: cd tool/usb_monitor && flutter run -d linux

import 'dart:async';
import 'dart:convert';
import 'dart:io';

import 'package:flutter/material.dart';

void main() => runApp(const UsbMonitorApp());

/// USB-serial chips found on ESP boards.
const knownChips = {
  '10c4:ea60': 'CP2102 / CP210x',
  '1a86:7523': 'CH340',
  '1a86:55d4': 'CH9102',
  '0403:6001': 'FTDI FT232',
  '303a:1001': 'ESP32-S3/C3 native USB',
};

const _pollEvery = Duration(milliseconds: 250);
const _historyLength = 240; // 240 × 250 ms = the last 60 s
const _stableAfter = Duration(seconds: 5);
const _recentWindow = Duration(seconds: 30);

enum Link { none, unstable, stable }

enum EventKind { connected, disconnected, error, info }

class UsbEvent {
  UsbEvent(this.kind, this.text) : time = DateTime.now();
  final DateTime time;
  final EventKind kind;
  final String text;
}

/// What the polling sees right now.
class Presence {
  const Presence({this.chip, this.busPath, this.speed, this.tty});
  final String? chip; // null = not on the bus
  final String? busPath; // like 1-3
  final String? speed; // Mbit/s
  final String? tty; // like /dev/ttyUSB0
  bool get present => chip != null;
}

Presence readPresence() {
  final dir = Directory('/sys/bus/usb/devices');
  if (!dir.existsSync()) return const Presence();
  for (final d in dir.listSync()) {
    final vendor = File('${d.path}/idVendor');
    if (!vendor.existsSync()) continue;
    try {
      final id =
          '${vendor.readAsStringSync().trim()}:'
          '${File('${d.path}/idProduct').readAsStringSync().trim()}';
      final chip = knownChips[id];
      if (chip == null) continue;
      String? speed;
      try {
        speed = File('${d.path}/speed').readAsStringSync().trim();
      } catch (_) {}
      return Presence(
        chip: chip,
        busPath: d.uri.pathSegments.where((s) => s.isNotEmpty).last,
        speed: speed,
        tty: _findTty(),
      );
    } catch (_) {
      // The device left while we read it: treat it as gone.
    }
  }
  return const Presence();
}

String? _findTty() {
  for (final name in ['ttyUSB0', 'ttyUSB1', 'ttyACM0', 'ttyACM1']) {
    if (File('/dev/$name').existsSync()) return '/dev/$name';
  }
  return null;
}

class UsbMonitorApp extends StatelessWidget {
  const UsbMonitorApp({super.key});

  @override
  Widget build(BuildContext context) {
    return MaterialApp(
      title: 'ESP USB monitor',
      debugShowCheckedModeBanner: false,
      theme: ThemeData(colorSchemeSeed: Colors.teal, useMaterial3: true),
      darkTheme: ThemeData(
        colorSchemeSeed: Colors.teal,
        brightness: Brightness.dark,
        useMaterial3: true,
      ),
      builder: (context, child) =>
          Directionality(textDirection: TextDirection.rtl, child: child!),
      home: const MonitorPage(),
    );
  }
}

class MonitorPage extends StatefulWidget {
  const MonitorPage({super.key});

  @override
  State<MonitorPage> createState() => _MonitorPageState();
}

class _MonitorPageState extends State<MonitorPage> {
  Presence _now = const Presence();
  final List<UsbEvent> _events = [];
  final List<Link> _history = [];
  DateTime? _connectedSince;
  Duration _longest = Duration.zero;
  int _connects = 0;
  int _disconnects = 0;
  int _errors = 0;
  bool _sound = true;
  String? _journalProblem;
  bool _testing = false;

  /// Opens the serial port and reads for 3 s. Opening resets the board
  /// (RTS), so its boot log must arrive: proof that data really flows.
  Future<void> _testData() async {
    final tty = _now.tty;
    if (tty == null || _testing) return;
    setState(() => _testing = true);
    _add(EventKind.info, 'اختبار الـ data على $tty (البورد هيعمل reset)...');
    final r = await Process.run('bash', [
      '-c',
      'stty -F $tty 115200 raw -echo 2>&1 || exit 3; '
          'timeout 3 cat $tty | wc -c',
    ]);
    final out = '${r.stdout}'.trim();
    final bytes = int.tryParse(out.split('\n').last.trim());
    if (r.exitCode == 3 || bytes == null) {
      _errors++;
      _add(
        EventKind.error,
        'اختبار الـ data فشل: مش قادر أفتح الـ port ($out)',
      );
    } else if (bytes == 0) {
      _add(EventKind.error, 'الـ port اتفتح بس موصلش ولا byte من البورد');
    } else {
      _add(EventKind.connected, 'الـ data شغالة: وصل $bytes byte من البورد');
    }
    setState(() => _testing = false);
  }

  Timer? _timer;
  Process? _journal;

  @override
  void initState() {
    super.initState();
    _now = readPresence();
    if (_now.present) _connectedSince = DateTime.now();
    _add(
      EventKind.info,
      _now.present
          ? 'البداية: البورد متوصّل (${_now.chip})'
          : 'البداية: مفيش بورد على الـ USB',
    );
    _timer = Timer.periodic(_pollEvery, (_) => _poll());
    _startJournal();
  }

  @override
  void dispose() {
    _timer?.cancel();
    _journal?.kill();
    super.dispose();
  }

  // --- sources ---------------------------------------------------------

  void _poll() {
    final next = readPresence();
    if (next.present != _now.present) {
      if (next.present) {
        _connectedSince = DateTime.now();
      } else {
        _endConnection();
      }
    }
    _now = next;
    _history.add(_link());
    if (_history.length > _historyLength) _history.removeAt(0);
    setState(() {});
  }

  Future<void> _startJournal() async {
    try {
      final p = await Process.start('journalctl', [
        '-k',
        '-f',
        '-n',
        '0',
        '-o',
        'cat',
      ]);
      _journal = p;
      p.stdout
          .transform(utf8.decoder)
          .transform(const LineSplitter())
          .listen(_onKernelLine);
      p.stderr.transform(utf8.decoder).listen((e) {
        if (e.trim().isNotEmpty) setState(() => _journalProblem = e.trim());
      });
    } catch (e) {
      setState(() => _journalProblem = 'مش قادر أشغّل journalctl: $e');
    }
  }

  // Kernel lines look like "usb 1-3: USB disconnect, device number 6".
  static final _usbLine = RegExp(r'^usb (\d+-[\d.]+): (.*)$');
  static final _errorText = RegExp(
    r'error -\d+|not accepting address|not responding|unable to enumerate|'
    r'descriptor read|cannot reset|over-current',
    caseSensitive: false,
  );

  void _onKernelLine(String line) {
    if (line.contains('cp210x') || line.contains('ch341')) {
      if (line.contains('now attached to')) {
        _add(EventKind.info, 'الـ serial port جاهز: ${line.split(' ').last}');
      } else if (_errorText.hasMatch(line) ||
          line.contains('status: -') ||
          line.contains('Unable to')) {
        // Enumerated, but data to the chip fails: marginal D+ / D-.
        _errors++;
        _add(EventKind.error, 'الـ data مش بتعدّي: $line');
      }
      return;
    }
    final m = _usbLine.firstMatch(line);
    if (m == null) return;
    final port = m.group(1)!;
    final text = m.group(2)!;

    if (text.startsWith('New USB device found')) {
      final ids = RegExp(r'idVendor=(\w+), idProduct=(\w+)').firstMatch(text);
      final key = ids == null ? '' : '${ids.group(1)}:${ids.group(2)}';
      final chip = knownChips[key];
      if (chip != null) {
        _connects++;
        _add(EventKind.connected, 'اتوصل: $chip على port $port');
        _beep(true);
      }
    } else if (text.startsWith('USB disconnect')) {
      if (port == _now.busPath || !_now.present) {
        _disconnects++;
        _add(EventKind.disconnected, 'اتفصل من port $port');
        _beep(false);
      }
    } else if (_errorText.hasMatch(text)) {
      _errors++;
      _add(EventKind.error, 'خطأ في الإشارة على port $port: $text');
    }
  }

  // --- state -------------------------------------------------------------

  void _endConnection() {
    final since = _connectedSince;
    if (since != null) {
      final lasted = DateTime.now().difference(since);
      if (lasted > _longest) _longest = lasted;
    }
    _connectedSince = null;
  }

  int _recent(EventKind kind) {
    final cutoff = DateTime.now().subtract(_recentWindow);
    return _events
        .where((e) => e.kind == kind && e.time.isAfter(cutoff))
        .length;
  }

  Link _link() {
    if (!_now.present) return Link.none;
    final up = DateTime.now().difference(_connectedSince ?? DateTime.now());
    if (up < _stableAfter) return Link.unstable;
    if (_recent(EventKind.error) > 0 || _recent(EventKind.disconnected) > 0) {
      return Link.unstable;
    }
    return Link.stable;
  }

  void _add(EventKind kind, String text) {
    _events.insert(0, UsbEvent(kind, text));
    if (_events.length > 300) _events.removeLast();
    if (mounted) setState(() {});
  }

  void _beep(bool connected) {
    if (!_sound) return;
    final file = connected ? 'device-added.oga' : 'device-removed.oga';
    Process.run('paplay', [
      '/usr/share/sounds/freedesktop/stereo/$file',
    ]).ignore();
  }

  void _reset() {
    setState(() {
      _events.clear();
      _history.clear();
      _connects = _disconnects = _errors = 0;
      _longest = Duration.zero;
      if (_now.present) _connectedSince = DateTime.now();
      _add(EventKind.info, 'العدادات اتصفّرت');
    });
  }

  // --- UI ----------------------------------------------------------------

  static Color colorOf(Link l) => switch (l) {
    Link.none => const Color(0xFFD32F2F),
    Link.unstable => const Color(0xFFF57C00),
    Link.stable => const Color(0xFF2E7D32),
  };

  static String _fmt(Duration d) {
    if (d.inHours > 0) return '${d.inHours}h ${d.inMinutes % 60}m';
    if (d.inMinutes > 0) return '${d.inMinutes}m ${d.inSeconds % 60}s';
    return '${d.inSeconds}s';
  }

  @override
  Widget build(BuildContext context) {
    final link = _link();
    final up = _connectedSince == null
        ? Duration.zero
        : DateTime.now().difference(_connectedSince!);
    final (title, hint) = switch (link) {
      Link.none => (
        'مش متوصّل',
        'الكمبيوتر مش شايف الـ chip بتاع الـ USB. لو فيه أخطاء تحت، '
            'الكهربا واصلة بس أسلاك الـ data (D+ / D-) فيها مشكلة.',
      ),
      Link.unstable => (
        'متوصّل بس مش ثابت',
        'بيفصل أو فيه أخطاء في آخر 30 ثانية. غالبًا لحام أو تلامس في '
            'D+ / D-، أو كابل ضعيف.',
      ),
      Link.stable => (
        'متوصّل وثابت',
        'مفيش فصل ولا أخطاء في آخر 30 ثانية. حرّك الكابل بالراحة للتأكد.',
      ),
    };

    return Scaffold(
      appBar: AppBar(
        title: const Text('مراقب الـ USB للـ ESP'),
        actions: [
          IconButton(
            tooltip: _sound ? 'الصوت شغال' : 'الصوت مقفول',
            icon: Icon(_sound ? Icons.volume_up : Icons.volume_off),
            onPressed: () => setState(() => _sound = !_sound),
          ),
          TextButton.icon(
            onPressed: _now.tty == null || _testing ? null : _testData,
            icon: const Icon(Icons.swap_vert),
            label: Text(_testing ? 'بيختبر...' : 'اختبر الـ data'),
          ),
          IconButton(
            tooltip: 'صفّر العدادات',
            icon: const Icon(Icons.restart_alt),
            onPressed: _reset,
          ),
        ],
      ),
      body: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.stretch,
          children: [
            AnimatedContainer(
              duration: const Duration(milliseconds: 200),
              padding: const EdgeInsets.all(20),
              decoration: BoxDecoration(
                color: colorOf(link),
                borderRadius: BorderRadius.circular(16),
              ),
              child: Column(
                children: [
                  Text(
                    title,
                    style: const TextStyle(
                      color: Colors.white,
                      fontSize: 34,
                      fontWeight: FontWeight.bold,
                    ),
                  ),
                  const SizedBox(height: 6),
                  Text(
                    hint,
                    textAlign: TextAlign.center,
                    style: const TextStyle(color: Colors.white, fontSize: 15),
                  ),
                ],
              ),
            ),
            const SizedBox(height: 12),
            Wrap(
              spacing: 8,
              runSpacing: 8,
              children: [
                _stat('الـ chip', _now.chip ?? '—'),
                _stat('الـ port', _now.tty ?? '—'),
                _stat(
                  'السرعة',
                  _now.speed == null ? '—' : '${_now.speed} Mbit/s',
                ),
                _stat('متوصّل بقاله', _now.present ? _fmt(up) : '—'),
                _stat('أطول مدة', _fmt(_longest > up ? _longest : up)),
                _stat('مرات التوصيل', '$_connects'),
                _stat('مرات الفصل', '$_disconnects'),
                _stat('أخطاء الإشارة', '$_errors'),
              ],
            ),
            const SizedBox(height: 12),
            Text(
              'آخر 60 ثانية (الأحدث على اليمين)',
              style: Theme.of(context).textTheme.labelMedium,
            ),
            const SizedBox(height: 4),
            Directionality(
              textDirection: TextDirection.ltr,
              child: SizedBox(
                height: 28,
                child: CustomPaint(painter: _HistoryPainter(_history)),
              ),
            ),
            if (_journalProblem != null) ...[
              const SizedBox(height: 8),
              Text(
                'سجل الـ kernel مش متاح: $_journalProblem',
                style: const TextStyle(color: Colors.red),
              ),
            ],
            const SizedBox(height: 12),
            Text('الأحداث', style: Theme.of(context).textTheme.titleMedium),
            const SizedBox(height: 4),
            Expanded(
              child: Card(
                child: ListView.builder(
                  itemCount: _events.length,
                  itemBuilder: (context, i) => _eventTile(_events[i]),
                ),
              ),
            ),
          ],
        ),
      ),
    );
  }

  Widget _stat(String label, String value) => Card(
    margin: EdgeInsets.zero,
    child: Padding(
      padding: const EdgeInsets.symmetric(horizontal: 14, vertical: 10),
      child: Column(
        mainAxisSize: MainAxisSize.min,
        children: [
          Text(label, style: const TextStyle(fontSize: 12)),
          const SizedBox(height: 2),
          Text(
            value,
            textDirection: TextDirection.ltr,
            style: const TextStyle(fontSize: 18, fontWeight: FontWeight.bold),
          ),
        ],
      ),
    ),
  );

  Widget _eventTile(UsbEvent e) {
    final (icon, color) = switch (e.kind) {
      EventKind.connected => (Icons.usb, colorOf(Link.stable)),
      EventKind.disconnected => (Icons.usb_off, colorOf(Link.none)),
      EventKind.error => (Icons.warning_amber, colorOf(Link.unstable)),
      EventKind.info => (Icons.info_outline, Colors.grey),
    };
    final t = e.time;
    String two(int n) => n.toString().padLeft(2, '0');
    final time =
        '${two(t.hour)}:${two(t.minute)}:${two(t.second)}.'
        '${(t.millisecond ~/ 100)}';
    return ListTile(
      dense: true,
      leading: Icon(icon, color: color),
      title: Text(e.text),
      trailing: Text(time, textDirection: TextDirection.ltr),
    );
  }
}

/// The last 60 s as colored slices, oldest on the left.
class _HistoryPainter extends CustomPainter {
  _HistoryPainter(this.history);
  final List<Link> history;

  @override
  void paint(Canvas canvas, Size size) {
    final w = size.width / _historyLength;
    final bg = Paint()..color = const Color(0x22888888);
    canvas.drawRRect(
      RRect.fromRectAndRadius(Offset.zero & size, const Radius.circular(6)),
      bg,
    );
    final offset = _historyLength - history.length;
    for (var i = 0; i < history.length; i++) {
      final p = Paint()..color = _MonitorPageState.colorOf(history[i]);
      canvas.drawRect(
        Rect.fromLTWH((offset + i) * w, 0, w + 0.5, size.height),
        p,
      );
    }
  }

  @override
  bool shouldRepaint(_HistoryPainter old) => true;
}
