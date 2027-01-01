# Photon 2 air quality monitor

See live air quality readings in Home Assistant and find out when the sensor stops reporting. The Photon 2 takes a sample every three minutes. Home Assistant checks Particle Cloud once a minute.

| Dashboard view | What you can see |
| --- | --- |
| **Photon 2** | 19 readings, 24-hour graphs, the last successful sample and a warning after 10 minutes without fresh data |
| **Diagnostics** | Wi-Fi, cloud connection, sensor errors, memory, uptime, watchdog, reboot history and a reboot button with confirmation |

## Before you start

- Use a Photon 2 running this project's **v1.1.1** firmware for Device OS **5.9.0**. In [Particle Console](https://console.particle.io/), check that the device is online and exposes `air_quality_json`, `air_quality_diag` and the `air_quality_reboot` function. See [firmware and recovery notes](RECOVERY.md).
- Have your Particle **device ID** and an **access token** that can read the two variables and call the function. You do not need MQTT or custom dashboard cards.
- Back up your Home Assistant configuration. These instructions add one device to an existing installation. If you already have the same sensors or automations, migrate them instead of running two copies.

**Automatic recovery is enabled by default.** To start with monitoring only, add `initial_state: false` under the first automation's alias in [automations.yaml](home-assistant/automations.yaml) before installing. This disables Home Assistant's automatic reboot requests. The firmware still handles its own recovery.

## 1. Copy two files

Find the folder that contains your Home Assistant `configuration.yaml`. Create a folder there named `air_quality`. Copy [package.yaml](home-assistant/package.yaml) and [automations.yaml](home-assistant/automations.yaml) into it.

```text
configuration.yaml
secrets.yaml
air_quality/
  package.yaml
  automations.yaml
```

Leave your existing top-level `automations.yaml` alone. The package loads its own copy from the subfolder.

## 2. Add the private settings

Copy the four settings from [secrets.example.yaml](home-assistant/secrets.example.yaml) into your local `secrets.yaml`. Create it next to `configuration.yaml` if needed.

- Replace `YOUR_PARTICLE_ACCESS_TOKEN` once. Keep the prefix `Bearer` and the space before the token.
- Replace `YOUR_DEVICE_ID` in all three URLs with the same device ID. Keep the three different endings.

Keep the filled-in file private. The [Home Assistant secrets guide](https://www.home-assistant.io/docs/configuration/secrets/) explains how the references work. Never paste credentials into the dashboard or commit them to Git.

## 3. Enable the package

Merge this [example](home-assistant/configuration.example.yaml) into `configuration.yaml`. If you already have `homeassistant:` or `packages:`, keep each key only once and add the missing lines underneath.

```yaml
homeassistant:
  packages:
    air_quality: !include air_quality/package.yaml
```

Already using `packages: !include_dir_named packages`? Keep it. Put a file named `air_quality.yaml` in that packages directory containing just `!include ../air_quality/package.yaml`. Keep the two files from step 1 in their original location. See [Home Assistant packages](https://www.home-assistant.io/docs/configuration/packages/).

In **Developer tools → YAML**, select **Check configuration**. Resolve any errors before restarting Home Assistant Core. A restart briefly interrupts automations. Allow about four minutes for the first sample after a device restart.

## 4. Add the dashboard

1. Open **Settings → Dashboards** and create a new empty dashboard called **Air Quality**. Use `air-quality` as its URL path so the notification link opens Diagnostics.
2. Open that new dashboard. Select **Edit dashboard → ⋮ → Raw configuration editor**. Take control of the new dashboard if prompted.
3. Replace the contents of that editor with all of [dashboard.yaml](home-assistant/dashboard.yaml), starting with `views:`. Select **Save**, then **Done**.

Use a separate dashboard because pasting the YAML replaces every view in the selected dashboard. [Dashboard management guide](https://www.home-assistant.io/dashboards/dashboards/)

## 5. Check that it works

- Look for **19/19 sensors** and a recent timestamp. The sample number should increase about every three minutes even when the air readings stay the same.
- In **Diagnostics**, check the boot count, cloud connection, last sample and cloud confirmation. The graphs fill as Home Assistant records data. Longer charts depend on your history retention.
- To check the button without rebooting, select **Reboot Photon 2** and then **Cancel**. Confirming a reboot uses one attempt. After a successful reboot, the boot count increases and the first new sample starts at 1.

## What happens when readings stop?

| When | What happens |
| --- | --- |
| 10 minutes | Home Assistant warns about stale samples. Missing metadata or diagnostics also trigger a local notification after 10 minutes. |
| 15 minutes | The firmware tries to reconnect or restart the sensors. |
| 20 minutes | Home Assistant can request a reboot when recent diagnostics confirm stale device data and the cloud is connected. The firmware can recover independently when offline. |
| Three reboots in one incident | The firmware blocks further recovery resets. The button, automatic recovery and watchdog share the same limit. |
| 30 healthy minutes | The firmware restores the three attempts. A power cycle alone does not clear the incident. |

The two [automations](home-assistant/automations.yaml) handle alerts and automatic recovery. The [package](home-assistant/package.yaml) contains the sensors, REST command and shared reboot script. It uses the current boot count so a delayed retry cannot restart a later boot.

## Troubleshooting

- **No readings** - Check the device in Particle Console, the three URLs and the token prefix. After changing secrets, validate and restart Home Assistant.
- **Entity not found** - In **Developer tools → States**, search for `sensor.particle_` and `sensor.photon_`. If Home Assistant added a suffix such as `_2`, resolve duplicate entities or update the references in the package, automations and dashboard.
- **Reboot unavailable** - Check the cloud connection, diagnostic age and remaining attempts. An offline device cannot receive a cloud command. If the device is frozen and locked out, it needs local attention.
