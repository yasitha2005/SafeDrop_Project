import 'package:flutter/material.dart';
import 'package:firebase_database/firebase_database.dart';

class SettingsScreen extends StatefulWidget {
  const SettingsScreen({super.key});

  @override
  State<SettingsScreen> createState() => _SettingsScreenState();
}

class _SettingsScreenState extends State<SettingsScreen> {
  final DatabaseReference _settingsRef = FirebaseDatabase.instance.ref('safedrop/settings');

  bool loaded = false;
  double proximityCooldownSec = 10;
  double ultrasonicThresholdCM = 15;
  double photoCooldownSec = 20;
  bool flashEnabled = true;
  double flashDurationMs = 3000;

  @override
  void initState() {
    super.initState();
    _settingsRef.get().then((snapshot) {
      if (snapshot.exists) {
        final map = Map<String, dynamic>.from(snapshot.value as Map);
        setState(() {
          proximityCooldownSec =
              double.tryParse(map['proximityCooldownSec']?.toString() ?? '10') ?? 10;
          ultrasonicThresholdCM =
              double.tryParse(map['ultrasonicThresholdCM']?.toString() ?? '15') ?? 15;
          photoCooldownSec =
              double.tryParse(map['photoCooldownSec']?.toString() ?? '20') ?? 20;
          flashEnabled = (map['flashEnabled']?.toString() ?? '1') == '1';
          flashDurationMs =
              double.tryParse(map['flashDurationMs']?.toString() ?? '3000') ?? 3000;
          loaded = true;
        });
      } else {
        setState(() => loaded = true);
      }
    });
  }

  Future<void> _save() async {
    await _settingsRef.update({
      'proximityCooldownSec': proximityCooldownSec.round(),
      'ultrasonicThresholdCM': ultrasonicThresholdCM.round(),
      'photoCooldownSec': photoCooldownSec.round(),
      'flashEnabled': flashEnabled ? 1 : 0,
      'flashDurationMs': flashDurationMs.round(),
    });
    if (mounted) {
      ScaffoldMessenger.of(context).showSnackBar(
        const SnackBar(content: Text('Settings saved — the box picks these up within 60s')),
      );
    }
  }

  @override
  Widget build(BuildContext context) {
    if (!loaded) {
      return Scaffold(
        appBar: AppBar(title: const Text('Settings')),
        body: const Center(child: CircularProgressIndicator()),
      );
    }

    return Scaffold(
      appBar: AppBar(title: const Text('Settings')),
      body: SingleChildScrollView(
        padding: const EdgeInsets.all(20),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            const Text('Proximity alert cooldown',
                style: TextStyle(fontWeight: FontWeight.w600, fontSize: 16)),
            const Text(
              'How long to wait between repeated "someone nearby" alerts.',
              style: TextStyle(color: Colors.grey),
            ),
            Row(
              children: [
                Expanded(
                  child: Slider(
                    value: proximityCooldownSec,
                    min: 5,
                    max: 60,
                    divisions: 55,
                    label: '${proximityCooldownSec.round()}s',
                    onChanged: (v) => setState(() => proximityCooldownSec = v),
                  ),
                ),
                SizedBox(width: 48, child: Text('${proximityCooldownSec.round()}s')),
              ],
            ),
            const SizedBox(height: 24),
            const Text('Ultrasonic detection threshold',
                style: TextStyle(fontWeight: FontWeight.w600, fontSize: 16)),
            const Text(
              'Distance (cm) below which a parcel is considered present. Tune to your box depth.',
              style: TextStyle(color: Colors.grey),
            ),
            Row(
              children: [
                Expanded(
                  child: Slider(
                    value: ultrasonicThresholdCM,
                    min: 2,
                    max: 50,
                    divisions: 48,
                    label: '${ultrasonicThresholdCM.round()}cm',
                    onChanged: (v) => setState(() => ultrasonicThresholdCM = v),
                  ),
                ),
                SizedBox(width: 48, child: Text('${ultrasonicThresholdCM.round()}cm')),
              ],
            ),
            const SizedBox(height: 24),
            const Text('Photo cooldown',
                style: TextStyle(fontWeight: FontWeight.w600, fontSize: 16)),
            const Text(
              'Minimum time between camera captures for lock/proximity/manual requests. '
              'Tamper photos always bypass this and capture immediately.',
              style: TextStyle(color: Colors.grey),
            ),
            Row(
              children: [
                Expanded(
                  child: Slider(
                    value: photoCooldownSec,
                    min: 5,
                    max: 120,
                    divisions: 115,
                    label: '${photoCooldownSec.round()}s',
                    onChanged: (v) => setState(() => photoCooldownSec = v),
                  ),
                ),
                SizedBox(width: 48, child: Text('${photoCooldownSec.round()}s')),
              ],
            ),
            const SizedBox(height: 24),
            Row(
              children: [
                Expanded(
                  child: Text('Flash on capture',
                      style: const TextStyle(fontWeight: FontWeight.w600, fontSize: 16)),
                ),
                Switch(
                  value: flashEnabled,
                  onChanged: (v) => setState(() => flashEnabled = v),
                ),
              ],
            ),
            const Text(
              'Turn the onboard flash LED on or off for every photo capture.',
              style: TextStyle(color: Colors.grey),
            ),
            const SizedBox(height: 12),
            const Text('Flash duration',
                style: TextStyle(fontWeight: FontWeight.w600, fontSize: 16)),
            const Text(
              'How long the flash stays on before the photo is taken. Longer gives '
              'auto-exposure more time to adjust, at the cost of a slower capture.',
              style: TextStyle(color: Colors.grey),
            ),
            Row(
              children: [
                Expanded(
                  child: Slider(
                    value: flashDurationMs,
                    min: 100,
                    max: 5000,
                    divisions: 98,
                    label: '${(flashDurationMs / 1000).toStringAsFixed(1)}s',
                    onChanged: flashEnabled
                        ? (v) => setState(() => flashDurationMs = v)
                        : null,
                  ),
                ),
                SizedBox(width: 56, child: Text('${(flashDurationMs / 1000).toStringAsFixed(1)}s')),
              ],
            ),
            const SizedBox(height: 24),
            SizedBox(
              width: double.infinity,
              height: 52,
              child: FilledButton(onPressed: _save, child: const Text('Save settings')),
            ),
          ],
        ),
      ),
    );
  }
}
