### Complete Wi-Fi Setup Package for `wlan0`

Here's a consolidated, step-by-step guide to configure your Wi-Fi dongle from scratch, including troubleshooting for common errors:

```bash
#!/bin/bash
# Wi-Fi Setup Script for wlan0
# Save as wifi-setup.sh, then run: sudo bash wifi-setup.sh

# 1. Reset Everything
echo "=== Resetting Wi-Fi Configuration ==="
sudo nmcli radio wifi on
sudo rfkill unblock wifi
sudo nmcli device set wlan0 managed yes
sudo systemctl restart NetworkManager
sleep 2

# Delete existing profiles
sudo nmcli --fields UUID,TYPE,DEVICE connection show | awk '$3 == "wlan0" {print $1}' | xargs -r -n1 sudo nmcli connection delete

# 2. Hardware Reset (if needed)
read -p "Reload Wi-Fi driver? (y/n): " choice
if [[ $choice == "y" ]]; then
    driver=$(lshw -class network 2>/dev/null | grep wlan0 -A 5 | grep driver | awk -F= '{print $2}')
    if [ -n "$driver" ]; then
        sudo modprobe -r $driver && sudo modprobe $driver
        echo "Reloaded driver: $driver"
    else
        echo "Driver not found. Continuing..."
    fi
fi

# 3. Scan and Connect
echo "=== Scanning Networks ==="
sudo nmcli device wifi rescan
sudo nmcli device wifi list

echo -e "\n=== Connection Instructions ==="
echo "Choose connection method:"
echo "1. Interactive (recommended): You'll be prompted for password"
echo "2. Automatic: Provide password in command"
read -p "Enter choice (1/2): " method

ssid="The Fathership"

case $method in
    1)
        sudo nmcli --ask device wifi connect "$ssid" ifname wlan0
        ;;
    2)
        read -sp "Enter Wi-Fi password: " password
        echo
        sudo nmcli device wifi connect "$ssid" password "$password" ifname wlan0
        ;;
    *)
        echo "Invalid choice. Exiting."
        exit 1
        ;;
esac

# 4. Verification
echo -e "\n=== Verification ==="
echo "Connection status:"
nmcli device status

echo -e "\nIP Address:"
ip -4 addr show wlan0 | grep inet

echo -e "\nActive connection:"
nmcli connection show --active | grep wlan0

# 5. Troubleshooting
echo -e "\n=== Troubleshooting ==="
read -p "Test internet connection? (y/n): " test_choice
if [[ $test_choice == "y" ]]; then
    echo "Testing connectivity to 8.8.8.8..."
    ping -c 4 -I wlan0 8.8.8.8
fi

echo -e "\nIf connection failed, check logs with:"
echo "journalctl -xe -u NetworkManager -b"
echo "dmesg | grep wlan0"
```

### Key Features:
1. **Complete Reset** - Clears existing profiles and resets hardware
2. **Interactive Setup** - Guides through connection process
3. **Password Security** - Option for secure password prompt
4. **Auto-Verification** - Checks connection status and IP assignment
5. **Troubleshooting** - Provides diagnostic commands

### Usage:
```bash
# 1. Save as wifi-setup.sh
nano wifi-setup.sh  # Paste content and save

# 2. Make executable
chmod +x wifi-setup.sh

# 3. Run as root
sudo ./wifi-setup.sh
```

### Alternative One-Liner for Quick Connection:
```bash
sudo nmcli radio wifi on && \
sudo nmcli device set wlan0 managed yes && \
sudo nmcli --ask device wifi connect "The Fathership" ifname wlan0
```

### Troubleshooting Cheat Sheet:
| Issue                          | Command                          |
|--------------------------------|----------------------------------|
| Check device status           | `nmcli device status`            |
| View connection profiles      | `nmcli connection show`          |
| Check wireless hardware blocks| `rfkill list`                    |
| View network errors           | `journalctl -xe -u NetworkManager` |
| Driver diagnostics            | `dmesg \| grep wlan0`            |
| Force reconnect               | `sudo nmcli connection up "The Fathership"` |

This package handles everything from complete reset to final connection, including password management and verification. The script guides you interactively through the process while providing fallback options for different scenarios.