You can change your DNS configuration using `nmcli` (NetworkManager command-line tool) by modifying the connection settings. Here’s how to do it:

### **1. List Available Connections**
First, check the available network connections:
```bash
nmcli connection show
```
Or for active connections:
```bash
nmcli connection show --active
```
Note the name (`NAME`) or UUID of the connection you want to modify.

---

### **2. Change DNS Servers**
#### **Temporary Change (Applies until next connection restart)**
```bash
nmcli connection modify "Your Connection Name" ipv4.dns "8.8.8.8 8.8.4.4"
nmcli connection modify "Your Connection Name" ipv6.dns "2001:4860:4860::8888 2001:4860:4860::8844"
```
Replace `"Your Connection Name"` with your actual connection name.

#### **Permanent Change (Persists after reboot)**
```bash
nmcli connection modify "Your Connection Name" ipv4.dns "8.8.8.8 8.8.4.4"
nmcli connection modify "Your Connection Name" ipv6.dns "2001:4860:4860::8888 2001:4860:4860::8844"
nmcli connection modify "Your Connection Name" ipv4.ignore-auto-dns yes  # Disable DHCP DNS
nmcli connection modify "Your Connection Name" ipv6.ignore-auto-dns yes  # Disable DHCP DNS
```

---

### **3. Apply the Changes**
After modifying the DNS settings, reactivate the connection:
```bash
nmcli connection down "Your Connection Name" && nmcli connection up "Your Connection Name"
```
Or:
```bash
nmcli connection reload
nmcli connection up "Your Connection Name"
```

---

### **4. Verify DNS Configuration**
Check if the new DNS servers are applied:
```bash
nmcli device show <interface> | grep DNS
```
Or:
```bash
cat /etc/resolv.conf
```

### **Example (Wi-Fi Connection)**
```bash
nmcli connection modify "MyWiFi" ipv4.dns "1.1.1.1 9.9.9.9"
nmcli connection modify "MyWiFi" ipv4.ignore-auto-dns yes
nmcli connection down "MyWiFi" && nmcli connection up "MyWiFi"
```

Now your DNS settings should be updated! Let me know if you need further help. 🚀

