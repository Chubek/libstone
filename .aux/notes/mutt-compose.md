Composing a new email in **Neomutt** is simple! Here’s how you do it, along with some useful tips for efficient email writing.

---

### **1. Basic Way to Compose a New Email**
- **From the index view**, press:  
```
m
```
- This opens the compose menu.
- Fill in the fields (`To:`, `Subject:`, etc.).
- Type your message in the editor (default is usually `vi` or `nano`).
- **Save & Exit** the editor (`:wq` in `vi`, `Ctrl+X` in `nano`).
- **Send the email** by pressing `y` (or discard with `q`).

---

### **2. Quick Compose with Pre-filled Fields**
If you already know the recipient and subject, you can start composing directly with:
```
neomutt -s "Your Subject" recipient@example.com
```
(or from inside Neomutt, type `m` and fill in the fields).

---

### **3. Useful Keybindings While Composing**
| Key | Action |
|-----|--------|
| `i` | Insert a file into the email (e.g., a text file) |
| `a` | Attach a file (for binary attachments like PDFs) |
| `e` | Re-open the editor to modify the email |
| `r` | Enable/disable rich-text (HTML) mode |
| `v` | Toggle visibility of headers (Cc, Bcc, etc.) |
| `y` | Send the email |
| `q` | Abort (discard the draft) |

---

### **4. Change the Default Editor**
Neomutt uses `$EDITOR` (usually `vi`/`nano`). To change it (e.g., to `micro` or `vim`), add to `neomuttrc`:
```neomuttrc
set editor = "vim"   # or "nano", "micro", "emacs", etc.
```

---

### **5. Add Signatures Automatically**
To append a signature file (e.g., `~/.mutt/signature`), add:
```neomuttrc
set signature = "~/.mutt/signature"
set edit_headers = yes  # Lets you edit headers (To, Cc, etc.) in the editor
```

---

### **6. Reply & Forward Emails**
- **Reply to a selected email**: `r` (reply to sender) or `g` (group reply to all).
- **Forward an email**: `f`.

---

### **7. Drafts Support**
If you configured `postponed = "+Drafts"` (as in your IMAP config), you can:
- **Save a draft**: Press `Ctrl+D` while composing.
- **Resume later**: From the main menu, press `p` to access drafts.

---

### **8. Attachments**
- **Attach a file**: Press `a` and browse to the file.
- **View attachments**: While reading an email, press `v` to toggle the attachment list, then `Enter` to open.

---

### **Bonus: Faster Composing with Macros**
Add this to `neomuttrc` for quick actions:
```neomuttrc
# Quick compose with template
macro compose T "<insert-file>~/.mutt/template.txt<enter>" "Insert template"
```

---

### **Troubleshooting**
- If nothing happens when pressing `m`, check:
- Your SMTP settings (if sending fails).
- That `sendmail` or `msmtp` is properly configured.

Would you like help setting up **HTML email**, **PGP encryption**, or **custom templates**? Let me know! 🚀