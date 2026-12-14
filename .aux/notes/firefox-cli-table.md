Firefox provides a variety of command-line arguments that you can use to customize its behavior when launching it. These are particularly useful for automation, testing, and advanced configurations. Here's a tour of the most commonly used CLI arguments for Firefox:

| **Command-Line Argument**        | **Description**                                                                                                   |
|----------------------------------|-------------------------------------------------------------------------------------------------------------------|
| **`-new-tab`**                   | Opens a new tab with the specified URL. Example: `firefox -new-tab https://www.mozilla.org`                      |
| **`-new-window`**                | Opens a new Firefox window with the specified URL. Example: `firefox -new-window https://www.mozilla.org`        |
| **`-private`**                   | Launches Firefox in private browsing mode.                                                                       |
| **`-profile <path>`**            | Specifies the profile directory to use. Example: `firefox -profile /path/to/profile`                             |
| **`-safe-mode`**                 | Starts Firefox in Safe Mode (disables extensions, themes, and hardware acceleration).                            |
| **`-browser`**                   | Opens the browser window. This is the default behavior when no other arguments are passed.                       |
| **`-url <URL>`**                 | Opens the specified URL in Firefox. Similar to `-new-tab`. Example: `firefox -url https://www.mozilla.org`       |
| **`-search <string>`**           | Performs a search for the specified string using the default search engine. Example: `firefox -search "GitHub"`  |
| **`-screenshot [options]`**      | Takes a screenshot of a specified webpage. Can include options like `--window-size`, `--fullpage`. Example: `firefox -screenshot https://www.mozilla.org` |
| **`-remote <command>`**          | Executes commands in a running instance of Firefox. Example: `firefox -remote "ping()"`                         |
| **`-headless`**                  | Launches Firefox in headless mode (useful for automated testing or running without a GUI).                       |
| **`-setDefaultBrowser`**         | Sets Firefox as the default system browser.                                                                      |
| **`-P <profile>`**               | Specifies the profile name to use. Example: `firefox -P "MyProfile"`                                             |
| **`-installer`**                 | Launches the installer interface for Firefox.                                                                    |
| **`-devtools`**                  | Opens Developer Tools automatically on launch.                                                                   |
| **`-geo <latitude,longitude>`**  | Sets the geographical location for geolocation testing. Example: `firefox -geo 37.7749,-122.4194`                |
| **`-width <pixels>`**            | Sets the width of the browser window. Example: `firefox -width 1024`                                             |
| **`-height <pixels>`**           | Sets the height of the browser window. Example: `firefox -height 768`                                            |
| **`-fullscreen`**                | Launches Firefox in fullscreen mode.                                                                             |
| **`-private-window <URL>`**      | Opens the specified URL in a private browsing window. Example: `firefox -private-window https://www.mozilla.org` |
| **`-new-instance`**              | Starts a new instance of Firefox, even if another instance is already running.                                   |
| **`-version`**                   | Displays the current version of Firefox.                                                                         |
| **`-help`**                      | Displays help information about Firefox's command-line arguments.                                                |

These CLI arguments give you the flexibility to interact with Firefox programmatically or configure it for specific use cases. Let me know if you'd like examples or more details on specific arguments!