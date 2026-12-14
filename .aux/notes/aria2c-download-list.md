To manage a download queue with `aria2c`, you can use one of these methods depending on your workflow:

### 1. **Input File Queue (Static List)**
Create a text file (e.g., `queue.txt`) with one download per line, then process them sequentially:
```bash
aria2c -j 1 -i queue.txt
```
- **`-j 1`**: Limits concurrent downloads to 1 (sequential queue)
- **Example `queue.txt`**:
```
https://example.com/file1.zip
https://example.com/file2.iso
out=custom_filename.ext  # Optional filename override
dir=/path/to/save        # Optional save directory
```

---

### 2. **Session-based Queue (Resumable)**
Save active downloads to a session file for persistent queues:
```bash
aria2c --save-session=queue.txt --input-file=queue.txt
```
1. Start downloads:
```bash
aria2c --save-session=queue.txt
```
2. Add new downloads by editing `queue.txt` while `aria2c` is running
3. Press `Ctrl+C` to pause, then resume later:
```bash
aria2c --save-session=queue.txt --input-file=queue.txt
```

---

### 3. **RPC Queue (Dynamic Management)**
Use the JSON-RPC API for real-time queue control:

#### Step 1: Start the RPC daemon
```bash
aria2c --enable-rpc --rpc-listen-all --rpc-secret=MY_SECRET --daemon
```

#### Step 2: Add downloads to the queue
```bash
# Add first download
aria2c --rpc-secret=MY_SECRET "https://example.com/file1.zip"

# Add subsequent items
aria2c --rpc-secret=MY_SECRET "https://example.com/file2.iso"
```
**Note**: Downloads will queue automatically if `--max-concurrent-downloads` is set (default: 5).

#### Manage the queue:
- **List active downloads**:
```bash
aria2p --secret=MY_SECRET list
```
- **Pause/Resume**:
```bash
aria2p pause ALL   # Pause all
aria2p resume ALL  # Resume all
```
*(Install `aria2p` first: `pip install aria2p`)*

---

### Key Options for Queue Control
| Option | Description |
|--------|-------------|
| `-j N` | Max concurrent downloads (set to 1 for strict FIFO) |
| `--max-overall-download-limit=200K` | Global speed limit |
| `--save-session-interval=60` | Auto-save session every N seconds |
| `--auto-save-interval=30` | Save progress every N seconds |

### Pro Tips:
- **Prioritize downloads**: Use `aria2p change_position GID 1` to move a download to the top
- **Save to different folders**: Prefix URLs in your input file with `dir=/custom/path`
- **Handle errors**: `--max-tries=5 --retry-wait=30` auto-retries failed downloads
- **Web UI**: Use [AriaNg](https://github.com/mayswind/AriaNg) for browser-based queue management

Choose the method that best fits your workflow. For static lists, use input files. For dynamic queues, RPC provides the most flexibility.