| Library       | Description                                                                 | Common Usage Examples                                        |
|---------------|-----------------------------------------------------------------------------|--------------------------------------------------------------|
| Enumerable    | Provides traversal and collection methods for any class including arrays, hashes, etc.  | Using methods such as `map`, `select`, `reduce`              |
| Kernel        | Supplies fundamental methods available in every Ruby object (e.g., I/O, object conversion). | Calling methods like `puts`, `print`, `exit`, and `require`    |
| Object        | The base class from which all Ruby classes inherit, offering common behaviors.        | Methods like `to_s`, `nil?`; the parent for nearly all classes  |
| Math          | Contains mathematical constants and functions.                                        | Performing mathematical calculations such as `Math.sqrt`, `Math.sin` |
| File          | Provides operations to manipulate files on the filesystem.                            | Reading, writing, and checking files (`File.exist?`, `File.open`) |
| Dir           | Handles directory operations and queries.                                            | Listing directory entries and using glob patterns (`Dir.glob`)  |
| Time          | Manages dates and times, allowing manipulation and formatting of time objects.         | `Time.now`, formatting timestamps                           |
| Date          | Offers date objects and methods for working with dates (requires `require 'date'`).     | Parsing dates, date arithmetic like adding days              |
| JSON          | Supports parsing and generating JSON formatted data (requires `require 'json'`).         | Converting Ruby objects to/from JSON for API communication      |
| OpenURI       | Extends Kernel#open to allow opening URLs as if they were files (requires `require 'open-uri'`). | Fetching content from the web with `open(url)`                |
| Net::HTTP     | Provides HTTP client capabilities to make web requests.                                | Making GET, POST, and other HTTP calls to web APIs              |
| URI           | Parses and handles Uniform Resource Identifiers.                                      | Validating and dissecting URLs                               |
| CGI           | Facilitates building CGI web applications and handling web forms (requires `require 'cgi'`). | Parsing query parameters and outputting HTML for CGI scripts   |
| Logger        | Supplies a flexible logging utility for outputting messages with different severity levels. | Logging errors, warnings, info messages using `Logger.new`       |
| Tempfile      | Creates temporary files that are automatically deleted when no longer needed.         | Handling file data temporarily without manual file cleanup     |
| Marshal       | Serializes and deserializes Ruby objects to and from byte streams.                      | Saving objects to disk or sending them over a network           |
| Zlib          | Provides tools for compressing and decompressing data (using gzip, deflate etc.).        | Compressing strings or files using Zlib methods                |
| Socket        | Offers low-level networking, supporting TCP, UDP, and other protocols.                  | Creating servers and clients, establishing socket connections     |
| StringIO      | Emulates IO objects based on strings to allow in-memory I/O operations.                 | Testing file operations or processing data streams in memory      |
