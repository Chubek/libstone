Below is a table covering many of Ruby’s built‐in (standard library) libraries. This list isn’t “every single one” (Ruby’s stdlib is quite extensive), but it does include many of the most frequently used libraries along with a brief description of their primary functionalities.

| **Library**      | **Functionality / Description**                                                                                                                                                          |
|------------------|------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------|
| **abbrev**       | Generates abbreviated forms for an array of strings (useful for command shortcuts or lookup tables).                                                                                     |
| **base64**       | Provides routines for Base64 encoding and decoding of binary data to/from text.                                                                                                           |
| **benchmark**    | Offers methods to measure and report the execution time of code blocks – ideal for performance testing and optimizations.                                                                   |
| **bigdecimal**   | Supports arbitrary-precision decimal arithmetic, useful when floating-point precision isn’t enough (e.g., financial calculations).                                                         |
| **csv**          | Allows reading from and writing to CSV (Comma-Separated Values) files with robust parsing and generation options.                                                                          |
| **date**         | Provides classes and methods for handling dates, performing date arithmetic, and formatting dates.                                                                                        |
| **dbm**          | Serves as an interface to simple file‐based database libraries (e.g., for key–value storage).                                                                                              |
| **delegate**     | Simplifies object delegation by forwarding method calls from one object to another, making it easier to build proxy or wrapper objects.                                                     |
| **digest**       | Implements multiple cryptographic hash functions (such as MD5, SHA1, and SHA256) for creating message digests or checksums.                                                                 |
| **drb**          | Distributed Ruby allows Ruby objects to communicate across different processes or machines as if they were local objects.                                                                   |
| **erb**          | Embeds Ruby code within a text document, most commonly used for templating HTML or other text content.                                                                                    |
| **etc**          | Provides access to information typically stored in Unix user and group databases, such as user names, group IDs, and other system details.                                                  |
| **fileutils**    | Contains high-level methods for manipulating files and directories (copying, moving, deleting, etc.) – a go-to for file system operations.                                                    |
| **find**         | Supports traversing a directory tree, letting you locate files or directories that match certain criteria.                                                                                 |
| **forwardable**  | Offers a way to delegate specified methods to a designated object, simplifying the creation of wrapper classes.                                                                              |
| **io/console**   | Provides additional methods for console input/output, including reading characters in raw mode or controlling terminal settings.                                                           |
| **ipaddr**       | Enables parsing, manipulation, and calculation with IP addresses (both IPv4 and IPv6).                                                                                                     |
| **json**         | Parses and generates JSON data. Often used in web applications to communicate with APIs or store structured data.                                                                           |
| **logger**       | Supplies a flexible logging utility with multiple severity levels (e.g., debug, info, warn, error) that can output to files, consoles, or other streams.                                   |
| **matrix**       | Implements mathematical matrix operations, supporting basic arithmetic, determinants, inverses, and more advanced linear algebra computations.                                              |
| **net/ftp**      | Implements the FTP protocol, providing functionality to upload and download files over the File Transfer Protocol.                                                                           |
| **net/http**     | Provides an HTTP client to issue web requests and process responses, supporting GET, POST, and other HTTP methods.                                                                           |
| **net/imap**     | Offers connectivity to IMAP mail servers, enabling email retrieval and mailbox management.                                                                                               |
| **net/pop**      | Implements the POP3 protocol for downloading emails from a mail server.                                                                                                                  |
| **net/smtp**     | Facilitates sending emails via the Simple Mail Transfer Protocol (SMTP).                                                                                                                 |
| **open-uri**     | Allows you to open URLs as if they were IO objects, making it simple to read content from the web using a familiar IO interface.                                                              |
| **optparse**     | Implements command-line option parsing, allowing you to define and parse complex switches and options for your scripts or applications.                                                     |
| **ostruct**      | Provides an easy way to create data objects with arbitrary attributes, useful for configuration objects or flexible data containers.                                                         |
| **pathname**     | Supplies an object-oriented way to handle and manipulate file pathnames instead of using raw strings.                                                                                      |
| **pp**           | Pretty-prints Ruby objects in a more human-friendly way, helpful for debugging and logging complex data structures.                                                                         |
| **prime**        | Offers methods to generate prime numbers and check for primality, useful in mathematical computations or algorithmic challenges.                                                             |
| **pstore**       | Provides a file-based persistence mechanism for storing Ruby objects as a persistent hash-like structure (with built-in transactional support).                                             |
| **racc**         | A parser generator (similar to YACC) that allows you to build custom parsers using a formal grammar specification.                                                                          |
| **resolv**       | A pure-Ruby DNS resolver that doesn’t depend on the native system’s resolver library, useful for cross-platform network applications.                                                      |
| **set**          | Implements a collection class that stores unique items without any particular order, enabling operations like union, intersection, and difference.                                          |
| **shellwords**   | Safely splits a string into an array of tokens in the same way the UNIX shell does, often used for processing command-line input.                                                          |
| **socket**       | Provides low-level networking features to create and manage TCP, UDP, and other types of sockets for network programming.                                                                   |
| **stringio**     | Wraps a string in an IO-like object so you can use familiar IO methods (read, write, etc.) on a string as if it were a file.                                                                 |
| **strscan**      | Implements a lexical scanner for efficiently parsing strings with regular expressions and similar pattern-matching tasks.                                                                  |
| **tempfile**     | Creates temporary files that are securely managed (automatically deleted when no longer needed), ideal for intermediate storage or processing scratch data.                              |
| **time**         | Provides additional methods for handling, formatting, and calculating with time objects (complementing the core Time class).                                                                  |
| **timeout**      | Allows the execution of a block with a time limit, raising an error if the block takes too long to complete – useful for preventing infinite loops or stalled operations.                 |
| **uri**          | Offers utilities for parsing, combining, and manipulating Uniform Resource Identifiers (URIs), which are used extensively in web programming.                                             |
| **yaml**         | Parses and emits YAML data (using the Psych engine by default), commonly used for configuration files and data serialization in a human-readable format.                                 |
| **zlib**         | Provides capabilities for compression and decompression using the zlib library (e.g., handling gzip data), which is essential for processing compressed files and data streams.          |

---

### A Few Notes

- **Availability:** All of these libraries come bundled with Ruby’s standard distribution. Some (like JSON or YAML) may be implemented on top of external C libraries (e.g., Psych for YAML) but are invoked simply via a Ruby require (e.g., `require 'yaml'`).
- **Usage Patterns:** In many cases, you first `require` the library in your script (for example, `require 'csv'`) and then use the provided classes or modules. In interactive sessions (like IRB), many of these libraries are preloaded or can be quickly loaded with a simple require.
- **Not Exhaustive:** Ruby’s standard library is vast. The table above covers many of the “go-to” libraries used in day-to-day development, but there are additional libraries for more niche tasks.

This table should give you a comprehensive overview of the built-in Ruby libraries and their most frequently used functionalities. Do you want to see examples of how any of these libraries are used in practice?
