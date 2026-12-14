# Passdoq: The CLI-Based Password Manager

Passdoq is a CLI-based password & token manager. In this document, we describe how Passdoq works. Passdoq is written in C++. It sports features, such as:

- API-accessible: You can access Passdoq from your program via the Passdoq API, declared in ANSI C in `include/passdoq/passdoq-api.h`;
- Extensible: Passdoq is fully extensible, via several methods:
  - Modules: shared libraries, implementing the plugin interface, declared in ANSI C in `include/passdoq/passdoq-module.h`;
  - Lua Scripts: Passdoq embeds Lua, and allows you to write Lua scripts to extend and expand it. Inside Passdoq Lua scripts, you have access to `lpassdoq` library, which facilitates access to Passdoq internals;
  - Services: Passdoq provides microservices capability, managed by `passdoqdmd` daemon. To write a service, you declare the interface in the PassdoqSDL language, and generate a C file. You then implement your service, compile it, and deploy it using `passdoqdmd`;
- RPC: With Passdoq's RPC, you can install it on a remote host, e.g. a server, and call it from another host, or you can use this RPC for interoperability;
- Scriptable Runcom: The Passdoq configuration has limited scriptability. The traditional place Passdoq looks for the Runcom file is `~/.passdoqrc`, but `$XDG_CONFIG_HOME/psaadoq/Passdoq.cnf` is also acceptable. The Passdoq Runcom Language (PRL) is not very powerful, but it's enough for stuff that it necessitates. You can alo pass a config file via CLI, or specifiy it via `$PASSDOQ_RUNCOM_FILE`. You may includeo ther PRL files inside the main one, and each other. There won't be any cyclical import issues, because these files are *included*. We use ucpp library, so CPP macros are possible;
- Double-Encryption: We have a 'master key' and a 'data key'. The master key is dervied using Argon2id from what is provided by the user. The 'data key' protects the value, and it is randomly generated. One of the provided plugins, EphemeralDataKey, makes the data key ephemeral, and changes it on a basis given by the user;
- Secure Global Memory Storage: whenever a user asks for a password, we decrypt the enire vault, and we keep it in secure memory. Data remains there for a while, so services have access to it, and can use it for creating services;
- Auto-Copy: retrieved passwords, are by default, copied to clipboard. But you can serialize it to a file, or put it inside the Global Memory Storage. With a plugin, you can choose to use an IPC method to transfer undecyphered passwords;
- Indexed Search & Query: Whenever you add a password or a token, you need to provide metadata, e.g. a name or several tags. You can search saved passwords or tokens with these. Since it would be foolish to deserialize the vault every time you need to search for a secret, we provide an index;
- Password Generation: You can generate a password with Passdoq and use it for the service or any other purpose;
- Locking the Vault: you can lock the vault, either temporarily or until you unlock it yourself;

Libraries used by Passdoq:
- libclipboard for copying the password to clipboard;
- liblmdbx for keeping stuff in memory;
- msgpack11 for serialization and deserialization;
- libsodium for cryptography needs;
- nng for IPC needs;
- rpclib for RPC needs;
- ucpp for embedding C preprocessor in DSLs;
- Xapian for indexing tags and metadata;
- Lua and Sol2 for embedding and providing `lpassdoq` library;
- PEGTL for parsing needs;
- CLI11 for the command-line interface;
- libltdl for loading shared libraries;
- jemalloc for memory needs;

All these libraries are provided in the `third_party` directory. We provide a CMakeList.txt, a Meson spec file, and a Ninja spec file. Also an autotools spec file. 

The `docs/Doxyfile.in` directory is preprocessed by build tools to build documentation. All files provide docstrings. We also have `docs/manual`, which is embedded into the generated documentation.
