import 'dart:async';
import 'package:flutter/material.dart';
import 'package:google_fonts/google_fonts.dart';
import 'package:firebase_core/firebase_core.dart';
import 'package:firebase_database/firebase_database.dart';
import 'package:firebase_messaging/firebase_messaging.dart';

// Generated automatically when you run `flutterfire configure` — see setup notes.
import 'firebase_options.dart';
import 'settings_screen.dart';

// ---------- Design tokens ----------
// A security/delivery product reads better dark and understated than bright
// Material default teal-on-white — brass evokes an actual lock, not an app icon.
class Palette {
  static const bg = Color(0xFF12151A);
  static const surface = Color(0xFF1B1F26);
  static const surfaceAlt = Color(0xFF232833);
  static const border = Color(0xFF2A2F38);
  static const accent = Color(0xFFD9A441); // brass — primary CTA color
  static const safe = Color(0xFF4CAF7D); // idle/unlocked
  static const danger = Color(0xFFE2574C); // locked/tamper
  static const warn = Color(0xFFE08E45); // proximity
  static const textPrimary = Color(0xFFF2F0EB);
  static const textSecondary = Color(0xFF9AA1AC);
}

void main() async {
  WidgetsFlutterBinding.ensureInitialized();
  await Firebase.initializeApp(options: DefaultFirebaseOptions.currentPlatform);
  runApp(const SafeDropApp());
}

class SafeDropApp extends StatelessWidget {
  const SafeDropApp({super.key});

  @override
  Widget build(BuildContext context) {
    final base = ThemeData(brightness: Brightness.dark, useMaterial3: true);

    return MaterialApp(
      title: 'SafeDrop',
      theme: base.copyWith(
        scaffoldBackgroundColor: Palette.bg,
        colorScheme: base.colorScheme.copyWith(
          primary: Palette.accent,
          surface: Palette.surface,
        ),
        textTheme: GoogleFonts.interTextTheme(base.textTheme).copyWith(
          headlineSmall: GoogleFonts.spaceGrotesk(
            fontSize: 26,
            fontWeight: FontWeight.w600,
            color: Palette.textPrimary,
          ),
          titleMedium: GoogleFonts.spaceGrotesk(
            fontWeight: FontWeight.w600,
            color: Palette.textPrimary,
          ),
          bodyMedium: GoogleFonts.inter(color: Palette.textPrimary),
          bodySmall: GoogleFonts.inter(color: Palette.textSecondary),
        ),
        appBarTheme: AppBarTheme(
          backgroundColor: Palette.bg,
          elevation: 0,
          titleTextStyle: GoogleFonts.spaceGrotesk(
            fontSize: 22,
            fontWeight: FontWeight.w600,
            color: Palette.textPrimary,
          ),
          iconTheme: const IconThemeData(color: Palette.textPrimary),
        ),
        cardTheme: CardThemeData(
          color: Palette.surface,
          elevation: 0,
          shape: RoundedRectangleBorder(
            borderRadius: BorderRadius.circular(14),
            side: const BorderSide(color: Palette.border),
          ),
        ),
        sliderTheme: SliderThemeData(
          activeTrackColor: Palette.accent,
          thumbColor: Palette.accent,
          inactiveTrackColor: Palette.border,
        ),
        switchTheme: SwitchThemeData(
          thumbColor: WidgetStateProperty.resolveWith(
              (states) => states.contains(WidgetState.selected) ? Palette.accent : Palette.textSecondary),
          trackColor: WidgetStateProperty.resolveWith(
              (states) => states.contains(WidgetState.selected) ? Palette.accent.withValues(alpha: 0.4) : Palette.border),
        ),
        dialogTheme: DialogThemeData(
          backgroundColor: Palette.surface,
          shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(16)),
        ),
        snackBarTheme: SnackBarThemeData(
          backgroundColor: Palette.surfaceAlt,
          contentTextStyle: GoogleFonts.inter(color: Palette.textPrimary),
          shape: RoundedRectangleBorder(borderRadius: BorderRadius.circular(10)),
        ),
      ),
      home: const SafeDropHome(),
    );
  }
}

class SafeDropHome extends StatefulWidget {
  const SafeDropHome({super.key});

  @override
  State<SafeDropHome> createState() => _SafeDropHomeState();
}

class _HistoryEntry {
  final String event;
  final int timestamp;
  final String? photoUrl;
  _HistoryEntry(this.event, this.timestamp, this.photoUrl);
}

class _SafeDropHomeState extends State<SafeDropHome> {
  final DatabaseReference _root = FirebaseDatabase.instance.ref('safedrop');

  bool connected = false; // becomes true once the first real data arrives
  String lockState = '';
  int lockStatus = 0; // 0 = unlocked, 1 = locked
  String proximity = '';
  String tamper = '';
  String sensorFault = '';
  int lastUpdated = 0; // epoch seconds, written by the ESP32
  int heartbeat = 0; // epoch seconds, written every 30s regardless of activity
  List<_HistoryEntry> history = [];

  Timer? _refreshTimer;

  Future<void> _registerForNotifications() async {
    final messaging = FirebaseMessaging.instance;

    // Android 13+ requires runtime permission for notifications
    await messaging.requestPermission();

    final token = await messaging.getToken();
    if (token != null) {
      await _root.child('deviceTokens').child(token).set(true);
    }

    // Keep the stored token current if it ever refreshes
    messaging.onTokenRefresh.listen((newToken) {
      _root.child('deviceTokens').child(newToken).set(true);
    });

    // Show a snackbar if a notification arrives while the app is open
    // (foreground notifications don't show as a system banner by default)
    FirebaseMessaging.onMessage.listen((message) {
      if (mounted && message.notification != null) {
        ScaffoldMessenger.of(context).showSnackBar(
          SnackBar(
            content: Text('${message.notification!.title}: ${message.notification!.body}'),
            backgroundColor: Palette.danger,
          ),
        );
      }
    });
  }

  @override
  void initState() {
    super.initState();

    _registerForNotifications();

    _root.child('lockState').onValue.listen((event) {
      setState(() {
        connected = true;
        lockState = event.snapshot.value?.toString() ?? '';
      });
    });
    _root.child('lockStatus').onValue.listen((event) {
      setState(() => lockStatus = int.tryParse(event.snapshot.value?.toString() ?? '0') ?? 0);
    });
    _root.child('proximity').onValue.listen((event) {
      setState(() => proximity = event.snapshot.value?.toString() ?? '');
    });
    _root.child('tamper').onValue.listen((event) {
      setState(() => tamper = event.snapshot.value?.toString() ?? '');
    });
    _root.child('sensorFault').onValue.listen((event) {
      setState(() => sensorFault = event.snapshot.value?.toString() ?? '');
    });
    _root.child('lastUpdated').onValue.listen((event) {
      setState(() => lastUpdated = int.tryParse(event.snapshot.value?.toString() ?? '0') ?? 0);
    });
    _root.child('heartbeat').onValue.listen((event) {
      setState(() => heartbeat = int.tryParse(event.snapshot.value?.toString() ?? '0') ?? 0);
    });
    _root.child('history').limitToLast(20).onValue.listen((event) {
      final raw = event.snapshot.value;
      if (raw is Map) {
        final entries = raw.values.map((v) {
          final map = Map<String, dynamic>.from(v as Map);
          return _HistoryEntry(
            map['event']?.toString() ?? '',
            int.tryParse(map['timestamp']?.toString() ?? '0') ?? 0,
            map['photoUrl']?.toString(),
          );
        }).toList();
        entries.sort((a, b) => b.timestamp.compareTo(a.timestamp)); // newest first
        setState(() => history = entries);
      }
    });

    // Refresh the "X ago" text every 30s even if no new data arrives
    _refreshTimer = Timer.periodic(const Duration(seconds: 30), (_) => setState(() {}));
  }

  @override
  void dispose() {
    _refreshTimer?.cancel();
    super.dispose();
  }

  // Device is considered offline if we haven't heard a heartbeat in 90s —
  // 3x the 30s write interval, giving some buffer for normal network hiccups
  // without false-flagging a healthy device as offline.
  bool get isDeviceOffline {
    if (heartbeat == 0) return false; // haven't received one yet, don't flag prematurely
    final nowSec = DateTime.now().millisecondsSinceEpoch ~/ 1000;
    return (nowSec - heartbeat) > 90;
  }

  String _timeAgo(int epochSeconds) {
    if (epochSeconds == 0) return 'never';
    final nowSec = DateTime.now().millisecondsSinceEpoch ~/ 1000;
    final diff = nowSec - epochSeconds;
    if (diff < 60) return '${diff}s ago';
    if (diff < 3600) return '${diff ~/ 60}m ago';
    if (diff < 86400) return '${diff ~/ 3600}h ago';
    return '${diff ~/ 86400}d ago';
  }

  Future<void> _requestPhoto() async {
    await _root.child('photoRequestReason').set('Manual capture');
    final nowSec = DateTime.now().millisecondsSinceEpoch ~/ 1000;
    await _root.child('photoRequestTimestamp').set(nowSec);
    if (mounted) {
      ScaffoldMessenger.of(context).showSnackBar(
        const SnackBar(content: Text('Photo requested — check Recent Activity shortly')),
      );
    }
  }

  Future<void> _confirmAndUnlock() async {
    final confirmed = await showDialog<bool>(
      context: context,
      builder: (ctx) => AlertDialog(
        title: const Text('Unlock SafeDrop?'),
        content: const Text('This will remotely unlock the box right now.'),
        actions: [
          TextButton(onPressed: () => Navigator.pop(ctx, false), child: const Text('Cancel')),
          FilledButton(
            style: FilledButton.styleFrom(backgroundColor: Palette.accent, foregroundColor: Colors.black),
            onPressed: () => Navigator.pop(ctx, true),
            child: const Text('Unlock'),
          ),
        ],
      ),
    );

    if (confirmed == true) {
      _root.child('unlockRequest').set(1);
      if (mounted) {
        ScaffoldMessenger.of(context).showSnackBar(
          const SnackBar(content: Text('Unlock command sent')),
        );
      }
    }
  }

  Future<void> _confirmAndLock() async {
    final confirmed = await showDialog<bool>(
      context: context,
      builder: (ctx) => AlertDialog(
        title: const Text('Lock SafeDrop now?'),
        content: const Text('Use this once you\u2019ve retrieved your package and closed the lid. If the lid is still open, it\u2019ll lock automatically as soon as you close it.'),
        actions: [
          TextButton(onPressed: () => Navigator.pop(ctx, false), child: const Text('Cancel')),
          FilledButton(
            style: FilledButton.styleFrom(backgroundColor: Palette.accent, foregroundColor: Colors.black),
            onPressed: () => Navigator.pop(ctx, true),
            child: const Text('Lock'),
          ),
        ],
      ),
    );

    if (confirmed == true) {
      _root.child('lockRequest').set(1);
      if (mounted) {
        ScaffoldMessenger.of(context).showSnackBar(
          const SnackBar(content: Text('Lock command sent')),
        );
      }
    }
  }

  @override
  Widget build(BuildContext context) {
    if (!connected) {
      return Scaffold(
        appBar: AppBar(title: const Text('SafeDrop')),
        body: Center(
          child: Column(
            mainAxisSize: MainAxisSize.min,
            children: [
              const CircularProgressIndicator(color: Palette.accent),
              const SizedBox(height: 16),
              Text('Connecting to SafeDrop...',
                  style: TextStyle(color: Palette.textSecondary)),
            ],
          ),
        ),
      );
    }

    final locked = lockStatus == 1;
    final heroColor = locked ? Palette.danger : Palette.safe;

    return Scaffold(
      appBar: AppBar(
        title: const Text('SafeDrop'),
        actions: [
          IconButton(
            icon: const Icon(Icons.settings_outlined),
            onPressed: () => Navigator.push(
              context,
              MaterialPageRoute(builder: (_) => const SettingsScreen()),
            ),
          ),
        ],
      ),
      body: SafeArea(
        child: Padding(
          padding: const EdgeInsets.fromLTRB(20, 8, 20, 20),
          child: Column(
            children: [
              if (isDeviceOffline) _OfflineBanner(text: _timeAgo(heartbeat)),

              // ---------- Hero: circular lock status ----------
              Container(
                width: 168,
                height: 168,
                decoration: BoxDecoration(
                  shape: BoxShape.circle,
                  color: Palette.surface,
                  border: Border.all(color: heroColor, width: 3),
                  boxShadow: [
                    BoxShadow(color: heroColor.withValues(alpha: 0.25), blurRadius: 28, spreadRadius: 2),
                  ],
                ),
                child: Column(
                  mainAxisAlignment: MainAxisAlignment.center,
                  children: [
                    Icon(locked ? Icons.lock_rounded : Icons.lock_open_rounded,
                        color: heroColor, size: 44),
                    const SizedBox(height: 8),
                    Text(
                      locked ? 'LOCKED' : 'UNLOCKED',
                      style: GoogleFonts.spaceGrotesk(
                        color: heroColor,
                        fontWeight: FontWeight.w700,
                        fontSize: 15,
                        letterSpacing: 1.2,
                      ),
                    ),
                  ],
                ),
              ),
              const SizedBox(height: 10),
              Text(lockState,
                  style: const TextStyle(color: Palette.textSecondary, fontSize: 13)),
              const SizedBox(height: 4),
              Text('Updated ${_timeAgo(lastUpdated)}',
                  style: const TextStyle(color: Palette.textSecondary, fontSize: 11)),
              const SizedBox(height: 18),

              // ---------- Compact status chips ----------
              Row(
                children: [
                  Expanded(
                    child: _StatusChip(
                      icon: Icons.directions_walk_rounded,
                      color: proximity.isNotEmpty ? Palette.warn : Palette.textSecondary,
                      label: 'Proximity',
                      active: proximity.isNotEmpty,
                    ),
                  ),
                  const SizedBox(width: 10),
                  Expanded(
                    child: _StatusChip(
                      icon: Icons.warning_rounded,
                      color: tamper.isNotEmpty ? Palette.danger : Palette.textSecondary,
                      label: 'Tamper',
                      active: tamper.isNotEmpty,
                    ),
                  ),
                  const SizedBox(width: 10),
                  Expanded(
                    child: _StatusChip(
                      icon: Icons.build_circle_outlined,
                      color: sensorFault.isNotEmpty ? Palette.warn : Palette.textSecondary,
                      label: 'Fault',
                      active: sensorFault.isNotEmpty,
                    ),
                  ),
                ],
              ),

              const SizedBox(height: 20),
              Align(
                alignment: Alignment.centerLeft,
                child: Text('Recent activity', style: Theme.of(context).textTheme.titleMedium),
              ),
              const SizedBox(height: 8),
              Expanded(
                child: history.isEmpty
                    ? const Center(
                        child: Text('No activity yet', style: TextStyle(color: Palette.textSecondary)))
                    : ListView.separated(
                        itemCount: history.length,
                        separatorBuilder: (_, __) => const Divider(color: Palette.border, height: 1),
                        itemBuilder: (context, i) {
                          final h = history[i];
                          return Padding(
                            padding: const EdgeInsets.symmetric(vertical: 8),
                            child: Row(
                              children: [
                                h.photoUrl != null
                                    ? GestureDetector(
                                        onTap: () => showDialog(
                                          context: context,
                                          builder: (_) => Dialog(
                                            backgroundColor: Colors.transparent,
                                            child: ClipRRect(
                                              borderRadius: BorderRadius.circular(12),
                                              child: Image.network(h.photoUrl!, fit: BoxFit.contain),
                                            ),
                                          ),
                                        ),
                                        child: ClipRRect(
                                          borderRadius: BorderRadius.circular(8),
                                          child: Image.network(
                                            h.photoUrl!,
                                            width: 40,
                                            height: 40,
                                            fit: BoxFit.cover,
                                            errorBuilder: (_, __, ___) => Container(
                                              width: 40,
                                              height: 40,
                                              color: Palette.surfaceAlt,
                                              child: const Icon(Icons.broken_image,
                                                  size: 18, color: Palette.textSecondary),
                                            ),
                                          ),
                                        ),
                                      )
                                    : Container(
                                        width: 40,
                                        height: 40,
                                        decoration: const BoxDecoration(
                                          color: Palette.surfaceAlt,
                                          shape: BoxShape.circle,
                                        ),
                                        child: const Icon(Icons.circle, size: 6, color: Palette.accent),
                                      ),
                                const SizedBox(width: 12),
                                Expanded(
                                  child: Text(h.event,
                                      style: const TextStyle(color: Palette.textPrimary, fontSize: 14)),
                                ),
                                Text(_timeAgo(h.timestamp),
                                    style: const TextStyle(color: Palette.textSecondary, fontSize: 11)),
                              ],
                            ),
                          );
                        },
                      ),
              ),
              const SizedBox(height: 14),
              SizedBox(
                width: double.infinity,
                height: 48,
                child: OutlinedButton.icon(
                  onPressed: _requestPhoto,
                  icon: const Icon(Icons.camera_alt_outlined, size: 18),
                  label: const Text('Take photo now'),
                  style: OutlinedButton.styleFrom(
                    foregroundColor: Palette.textPrimary,
                    side: const BorderSide(color: Palette.border),
                    shape: const StadiumBorder(),
                  ),
                ),
              ),
              const SizedBox(height: 10),
              SizedBox(
                width: double.infinity,
                height: 54,
                child: ElevatedButton.icon(
                  onPressed: locked ? _confirmAndUnlock : _confirmAndLock,
                  icon: Icon(locked ? Icons.lock_open_rounded : Icons.lock_rounded),
                  label: Text(
                    locked ? 'Remote unlock' : 'Lock now',
                    style: const TextStyle(fontSize: 15, fontWeight: FontWeight.w600),
                  ),
                  style: ElevatedButton.styleFrom(
                    backgroundColor: Palette.accent,
                    foregroundColor: Colors.black,
                    disabledBackgroundColor: Palette.surfaceAlt,
                    disabledForegroundColor: Palette.textSecondary,
                    shape: const StadiumBorder(),
                    elevation: 0,
                  ),
                ),
              ),
            ],
          ),
        ),
      ),
    );
  }
}

class _OfflineBanner extends StatelessWidget {
  final String text;
  const _OfflineBanner({required this.text});

  @override
  Widget build(BuildContext context) {
    return Container(
      width: double.infinity,
      padding: const EdgeInsets.all(12),
      margin: const EdgeInsets.only(bottom: 12),
      decoration: BoxDecoration(
        color: Palette.danger.withValues(alpha: 0.12),
        borderRadius: BorderRadius.circular(10),
        border: Border.all(color: Palette.danger.withValues(alpha: 0.4)),
      ),
      child: Row(
        children: [
          const Icon(Icons.wifi_off_rounded, color: Palette.danger, size: 18),
          const SizedBox(width: 8),
          Expanded(
            child: Text(
              'Device appears offline — data may be stale (last seen $text)',
              style: const TextStyle(color: Palette.danger, fontSize: 12),
            ),
          ),
        ],
      ),
    );
  }
}

class _StatusChip extends StatelessWidget {
  final IconData icon;
  final Color color;
  final String label;
  final bool active;

  const _StatusChip({
    required this.icon,
    required this.color,
    required this.label,
    required this.active,
  });

  @override
  Widget build(BuildContext context) {
    return Container(
      padding: const EdgeInsets.symmetric(vertical: 12),
      decoration: BoxDecoration(
        color: active ? color.withValues(alpha: 0.12) : Palette.surface,
        borderRadius: BorderRadius.circular(12),
        border: Border.all(color: active ? color.withValues(alpha: 0.5) : Palette.border),
      ),
      child: Column(
        children: [
          Icon(icon, color: color, size: 20),
          const SizedBox(height: 6),
          Text(label, style: TextStyle(color: color, fontSize: 11, fontWeight: FontWeight.w600)),
        ],
      ),
    );
  }
}
