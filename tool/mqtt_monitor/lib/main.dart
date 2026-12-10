// Bedaya MQTT monitor: every device on the broker, live. Online/offline,
// firmware, state, last telemetry, and commands with their acks. Built on
// bedaya_mqtt (the app side of the contract), so it is also a small
// example of a real Bedaya app.
//
// Run: tool/mqtt_monitor/run.sh   (default broker 192.168.1.25:1883)

import 'dart:async';
import 'dart:convert';

import 'package:bedaya_mqtt/bedaya_mqtt.dart';
import 'package:flutter/material.dart';

void main() => runApp(const MonitorApp());

const _defaultBroker = '192.168.1.25:1883';

class MonitorApp extends StatelessWidget {
  const MonitorApp({super.key});

  @override
  Widget build(BuildContext context) {
    return MaterialApp(
      title: 'Bedaya monitor',
      debugShowCheckedModeBanner: false,
      theme: ThemeData(colorSchemeSeed: Colors.indigo, useMaterial3: true),
      darkTheme: ThemeData(
        colorSchemeSeed: Colors.indigo,
        brightness: Brightness.dark,
        useMaterial3: true,
      ),
      builder: (context, child) =>
          Directionality(textDirection: TextDirection.rtl, child: child!),
      home: const MonitorPage(),
    );
  }
}

enum LogKind { online, offline, ok, failed, info }

class LogLine {
  LogLine(this.kind, this.text) : time = DateTime.now();
  final DateTime time;
  final LogKind kind;
  final String text;
}

class MonitorPage extends StatefulWidget {
  const MonitorPage({super.key});

  @override
  State<MonitorPage> createState() => _MonitorPageState();
}

class _MonitorPageState extends State<MonitorPage> {
  final _broker = TextEditingController(text: _defaultBroker);
  BedayaClient? _client;
  MqttConnectionState _conn = const Disconnected();
  Map<String, DeviceInfo> _devices = {};
  final Map<String, bool> _lastOnline = {};
  final Set<String> _busy = {}; // devices with a command in flight
  final List<LogLine> _log = [];
  final List<StreamSubscription<Object?>> _subs = [];
  Timer? _tick; // redraws "seen 3 s ago"

  @override
  void initState() {
    super.initState();
    _connect();
    _tick = Timer.periodic(const Duration(seconds: 1), (_) {
      if (mounted) setState(() {});
    });
  }

  @override
  void dispose() {
    _tick?.cancel();
    _close();
    super.dispose();
  }

  // --- connection --------------------------------------------------------

  Future<void> _close() async {
    for (final s in _subs) {
      await s.cancel();
    }
    _subs.clear();
    await _client?.close();
    _client = null;
  }

  Future<void> _connect() async {
    await _close();
    final parts = _broker.text.trim().split(':');
    final host = parts.first;
    final port = parts.length > 1 ? int.tryParse(parts[1]) ?? 1883 : 1883;
    setState(() {
      _devices = {};
      _lastOnline.clear();
      _conn = const Connecting();
    });
    _add(LogKind.info, 'بيتصل بـ $host:$port');

    final client = BedayaClient(
      ClientConfig(host: host, port: port, retryFirstConnect: true),
    );
    _client = client;
    _subs.add(client.connectionStates.listen((s) => setState(() => _conn = s)));
    _subs.add(client.devices.changes.listen(_onDevices));
    // Not awaited on purpose: the UI shows connectionStates instead.
    client.connect().catchError((Object e) {
      _add(LogKind.failed, 'فشل الاتصال بالـ broker: $e');
    });
  }

  void _onDevices(Map<String, DeviceInfo> all) {
    for (final d in all.values) {
      final before = _lastOnline[d.id];
      if (before != d.online) {
        if (before == null) {
          _add(
            LogKind.info,
            '${d.id}: ظهر (${d.online ? 'online' : 'offline'})',
          );
        } else {
          _add(
            d.online ? LogKind.online : LogKind.offline,
            '${d.id}: ${d.online ? 'رجع online' : 'بقى offline'}',
          );
        }
        _lastOnline[d.id] = d.online;
      }
    }
    setState(() => _devices = all);
  }

  // --- commands ------------------------------------------------------------

  Future<void> _send(String id, Command command) async {
    final client = _client;
    if (client == null) return;
    setState(() => _busy.add(id));
    final what = '${command.name} ${jsonEncode(command.params)}';
    final sw = Stopwatch()..start();
    try {
      final ack = await client.device(id).send(command);
      final ms = sw.elapsedMilliseconds;
      if (ack.ok) {
        _add(LogKind.ok, '$id: $what → ok ($ms ms)');
      } else {
        _add(LogKind.failed, '$id: $what → ok:false "${ack.error}" ($ms ms)');
      }
    } on CommandTimeoutException {
      _add(LogKind.failed, '$id: $what → مفيش رد في 10 ثواني');
    } catch (e) {
      _add(LogKind.failed, '$id: $what → $e');
    } finally {
      if (mounted) setState(() => _busy.remove(id));
    }
  }

  Future<void> _customCommand(String id) async {
    final name = TextEditingController(text: 'relay');
    final params = TextEditingController(text: '{"on": true}');
    final send = await showDialog<bool>(
      context: context,
      builder: (context) => AlertDialog(
        title: Text('command لـ $id'),
        content: Column(
          mainAxisSize: MainAxisSize.min,
          children: [
            TextField(
              controller: name,
              textDirection: TextDirection.ltr,
              decoration: const InputDecoration(labelText: 'name'),
            ),
            TextField(
              controller: params,
              textDirection: TextDirection.ltr,
              decoration: const InputDecoration(labelText: 'params (JSON)'),
            ),
          ],
        ),
        actions: [
          TextButton(
            onPressed: () => Navigator.pop(context, false),
            child: const Text('إلغاء'),
          ),
          FilledButton(
            onPressed: () => Navigator.pop(context, true),
            child: const Text('ابعت'),
          ),
        ],
      ),
    );
    if (send != true) return;
    Map<String, dynamic> p = {};
    final text = params.text.trim();
    if (text.isNotEmpty) {
      try {
        p = jsonDecode(text) as Map<String, dynamic>;
      } catch (_) {
        _add(LogKind.failed, 'الـ params مش JSON object: $text');
        return;
      }
    }
    await _send(id, Command(name.text.trim(), params: p));
  }

  Future<void> _forget(String id) async {
    final yes = await showDialog<bool>(
      context: context,
      builder: (context) => AlertDialog(
        title: Text('أمسح $id؟'),
        content: const Text(
          'هيمسح الـ status والـ state المحفوظين على الـ broker. '
          'لو الجهاز شغال هيرجع يظهر أول ما يتصل.',
        ),
        actions: [
          TextButton(
            onPressed: () => Navigator.pop(context, false),
            child: const Text('لأ'),
          ),
          FilledButton(
            onPressed: () => Navigator.pop(context, true),
            child: const Text('امسح'),
          ),
        ],
      ),
    );
    if (yes != true) return;
    try {
      await _client?.forgetDevice(id);
      _lastOnline.remove(id);
      _add(LogKind.info, '$id: اتمسح من الـ broker');
    } catch (e) {
      _add(LogKind.failed, 'مقدرتش أمسح $id: $e');
    }
  }

  void _add(LogKind kind, String text) {
    if (!mounted) return;
    setState(() {
      _log.insert(0, LogLine(kind, text));
      if (_log.length > 300) _log.removeLast();
    });
  }

  // --- UI ------------------------------------------------------------------

  static const _green = Color(0xFF2E7D32);
  static const _red = Color(0xFFD32F2F);
  static const _orange = Color(0xFFF57C00);

  (String, Color) _connLabel() => switch (_conn) {
    Connected() => ('متصل بالـ broker', _green),
    Connecting() => ('بيتصل...', _orange),
    Reconnecting(:final attempt, :final nextDelay) => (
      'بيحاول تاني (محاولة $attempt بعد ${nextDelay.inSeconds} ث)',
      _orange,
    ),
    Failed(:final error) => ('فشل: $error', _red),
    Disconnected() => ('مش متصل', _red),
  };

  static String _ago(DateTime? t) {
    if (t == null) return 'محفوظ من قبل (ممكن قديم)';
    final d = DateTime.now().difference(t);
    if (d.inSeconds < 60) return 'من ${d.inSeconds} ث';
    if (d.inMinutes < 60) return 'من ${d.inMinutes} د';
    return 'من ${d.inHours} س';
  }

  @override
  Widget build(BuildContext context) {
    final (connText, connColor) = _connLabel();
    final ids = _devices.keys.toList()..sort();
    final online = _devices.values.where((d) => d.online).length;

    return Scaffold(
      appBar: AppBar(title: const Text('أجهزة Bedaya')),
      body: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.stretch,
          children: [
            Row(
              children: [
                Expanded(
                  child: TextField(
                    controller: _broker,
                    textDirection: TextDirection.ltr,
                    decoration: const InputDecoration(
                      labelText: 'الـ broker (host:port)',
                      border: OutlineInputBorder(),
                      isDense: true,
                    ),
                    onSubmitted: (_) => _connect(),
                  ),
                ),
                const SizedBox(width: 8),
                FilledButton(onPressed: _connect, child: const Text('اتصل')),
              ],
            ),
            const SizedBox(height: 8),
            Row(
              children: [
                Icon(Icons.circle, size: 12, color: connColor),
                const SizedBox(width: 6),
                Expanded(child: Text(connText)),
                Text('${ids.length} جهاز، $online online'),
              ],
            ),
            const SizedBox(height: 12),
            Expanded(
              flex: 3,
              child: ids.isEmpty
                  ? const Center(
                      child: Text('لسه مفيش أجهزة. شغّل الـ board واستنى.'),
                    )
                  : ListView(
                      children: [
                        for (final id in ids) _deviceCard(_devices[id]!),
                      ],
                    ),
            ),
            const SizedBox(height: 8),
            Text('الأحداث', style: Theme.of(context).textTheme.titleMedium),
            Expanded(
              flex: 2,
              child: Card(
                child: ListView.builder(
                  itemCount: _log.length,
                  itemBuilder: (context, i) => _logTile(_log[i]),
                ),
              ),
            ),
          ],
        ),
      ),
    );
  }

  Widget _deviceCard(DeviceInfo d) {
    final connected = _conn is Connected;
    final busy = _busy.contains(d.id);
    final relay = d.state?.flag('relay');
    final color = d.online ? (d.lastSeen == null ? _orange : _green) : _red;

    return Card(
      child: Padding(
        padding: const EdgeInsets.all(14),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Row(
              children: [
                Icon(Icons.circle, color: color, size: 18),
                const SizedBox(width: 8),
                Text(
                  d.id,
                  textDirection: TextDirection.ltr,
                  style: const TextStyle(
                    fontSize: 20,
                    fontWeight: FontWeight.bold,
                  ),
                ),
                const SizedBox(width: 10),
                Text(
                  d.online ? 'online' : 'offline',
                  style: TextStyle(color: color, fontWeight: FontWeight.bold),
                ),
                const Spacer(),
                if (busy)
                  const SizedBox(
                    width: 18,
                    height: 18,
                    child: CircularProgressIndicator(strokeWidth: 2),
                  ),
                if (relay != null)
                  Switch(
                    value: relay,
                    onChanged: connected && d.online && !busy
                        ? (on) => _send(d.id, Command.relay(on: on))
                        : null,
                  ),
                IconButton(
                  tooltip: 'ابعت command',
                  icon: const Icon(Icons.send),
                  onPressed: connected && !busy
                      ? () => _customCommand(d.id)
                      : null,
                ),
                IconButton(
                  tooltip: 'امسحه من الـ broker',
                  icon: const Icon(Icons.delete_outline),
                  onPressed: connected ? () => _forget(d.id) : null,
                ),
              ],
            ),
            const SizedBox(height: 6),
            Wrap(
              spacing: 16,
              runSpacing: 4,
              children: [
                _kv('fw', d.firmwareVersion ?? '—'),
                _kv('v', '${d.contractVersion ?? '—'}'),
                _kv('آخر رسالة', _ago(d.lastSeen)),
              ],
            ),
            if (d.state != null && d.state!.values.isNotEmpty) ...[
              const SizedBox(height: 8),
              _values('state', d.state!.values),
            ],
            if (d.lastTelemetry != null) ...[
              const SizedBox(height: 6),
              _values('telemetry', d.lastTelemetry!.values),
            ],
          ],
        ),
      ),
    );
  }

  Widget _kv(String k, String v) => Row(
    mainAxisSize: MainAxisSize.min,
    children: [
      Text('$k: ', style: const TextStyle(color: Colors.grey)),
      Text(v),
    ],
  );

  Widget _values(String label, Map<String, Object?> values) => Wrap(
    spacing: 6,
    runSpacing: 6,
    crossAxisAlignment: WrapCrossAlignment.center,
    children: [
      Text('$label:', style: const TextStyle(color: Colors.grey)),
      for (final e in values.entries)
        Chip(
          visualDensity: VisualDensity.compact,
          label: Text(
            '${e.key}: ${jsonEncode(e.value)}',
            textDirection: TextDirection.ltr,
          ),
        ),
    ],
  );

  Widget _logTile(LogLine l) {
    final (icon, color) = switch (l.kind) {
      LogKind.online => (Icons.wifi, _green),
      LogKind.offline => (Icons.wifi_off, _red),
      LogKind.ok => (Icons.check_circle_outline, _green),
      LogKind.failed => (Icons.error_outline, _red),
      LogKind.info => (Icons.info_outline, Colors.grey),
    };
    String two(int n) => n.toString().padLeft(2, '0');
    final t = l.time;
    return ListTile(
      dense: true,
      leading: Icon(icon, color: color),
      title: Text(l.text),
      trailing: Text(
        '${two(t.hour)}:${two(t.minute)}:${two(t.second)}',
        textDirection: TextDirection.ltr,
      ),
    );
  }
}
