The equivalent of `nmcli` (Network Manager Command Line Interface) in Windows is `netsh` (Network Shell). Windows also provides additional tools like PowerShell cmdlets and the `Wi-Fi Direct` command-line tools for managing network connections. Here is how you can connect/disconnect interfaces and change connections via CLI in Windows 11:

### Using `netsh`:
1. **View Available Networks**:
   ```cmd
   netsh wlan show networks
   ```
   This command lists all available Wi-Fi networks.

2. **Connect to a Network**:
   ```cmd
   netsh wlan connect name="SSID_NAME"
   ```
   Replace `SSID_NAME` with the name of the Wi-Fi network.

3. **Disconnect from a Network**:
   ```cmd
   netsh wlan disconnect
   ```

4. **View Saved Profiles**:
   ```cmd
   netsh wlan show profiles
   ```

5. **Delete a Profile**:
   ```cmd
   netsh wlan delete profile name="PROFILE_NAME"
   ```
   Replace `PROFILE_NAME` with the saved profile name.

### Using PowerShell:
1. **List Available Wi-Fi Networks**:
   ```powershell
   Get-NetAdapter | Where-Object {$_.Status -eq "Up"}
   ```
   This command lists all active network interfaces.

2. **Set Static IP Address**:
   ```powershell
   New-NetIPAddress -InterfaceAlias "INTERFACE_NAME" -IPAddress "IP_ADDRESS" -DefaultGateway "GATEWAY_IP" -PrefixLength 24
   ```
   Replace `INTERFACE_NAME`, `IP_ADDRESS`, and `GATEWAY_IP` accordingly.

3. **Enable/Disable an Interface**:
   ```powershell
   Enable-NetAdapter -Name "INTERFACE_NAME"
   Disable-NetAdapter -Name "INTERFACE_NAME"
   ```

4. **Connect to a Wi-Fi Network**:
   ```powershell
   Connect-WiFi -SSID "SSID_NAME"
   ```
   Replace `SSID_NAME` with the Wi-Fi network's name.

These tools provide comprehensive control over networking in Windows 11 via the command line. You can explore more advanced configurations by diving into the documentation for `netsh` and PowerShell cmdlets.
To connect to a non-Wi-Fi interface in Windows (such as Ethernet or other network interfaces), you can use the following approaches via the Command Line Interface (CLI):

---

### Using `netsh`
#### 1. **List Available Interfaces**
To view all available network interfaces:
```cmd
netsh interface show interface
```
This will list all interfaces, along with their state (enabled/disabled) and administrative status.

#### 2. **Enable an Interface**
If the interface is disabled, enable it with this command:
```cmd
netsh interface set interface name="INTERFACE_NAME" admin=enabled
```
Replace `INTERFACE_NAME` with the name of the interface.

#### 3. **Set an IP Address**
Assign a static IP address to the interface:
```cmd
netsh interface ip set address name="INTERFACE_NAME" static IP_ADDRESS SUBNET_MASK DEFAULT_GATEWAY
```
Replace:
- `INTERFACE_NAME` with the name of the interface.
- `IP_ADDRESS` with the desired IP address.
- `SUBNET_MASK` with the subnet mask (e.g., `255.255.255.0`).
- `DEFAULT_GATEWAY` with the gateway IP address.

Example:
```cmd
netsh interface ip set address name="Ethernet" static 192.168.1.100 255.255.255.0 192.168.1.1
```

#### 4. **Set DNS Servers**
Configure DNS servers for the interface:
```cmd
netsh interface ip set dns name="INTERFACE_NAME" static DNS_SERVER
```
Replace `DNS_SERVER` with the DNS server IP (e.g., `8.8.8.8` for Google DNS).

Example:
```cmd
netsh interface ip set dns name="Ethernet" static 8.8.8.8
```

---

### Using PowerShell
#### 1. **List Available Interfaces**
To view all network adapters:
```powershell
Get-NetAdapter
```

#### 2. **Enable an Interface**
To enable a network interface:
```powershell
Enable-NetAdapter -Name "INTERFACE_NAME"
```

#### 3. **Set Static IP Address**
Assign a static IP address:
```powershell
New-NetIPAddress -InterfaceAlias "INTERFACE_NAME" -IPAddress "IP_ADDRESS" -PrefixLength SUBNET_MASK -DefaultGateway DEFAULT_GATEWAY
```
Example:
```powershell
New-NetIPAddress -InterfaceAlias "Ethernet" -IPAddress "192.168.1.100" -PrefixLength 24 -DefaultGateway "192.168.1.1"
```

#### 4. **Set DNS Servers**
Configure DNS servers:
```powershell
Set-DnsClientServerAddress -InterfaceAlias "INTERFACE_NAME" -ServerAddresses ("8.8.8.8", "8.8.4.4")
```

---

### Using `netsh` or PowerShell for Connection Management
Once the interface is enabled and properly configured, it should automatically connect if a valid network is detected. If you're troubleshooting connectivity issues, ensure:
- The cable is properly connected.
- The interface is enabled and configured with the correct network parameters (IP, subnet, gateway, DNS).
- The network switch/router is operational.

These commands give full control over non-Wi-Fi interfaces via the CLI in Windows 11.