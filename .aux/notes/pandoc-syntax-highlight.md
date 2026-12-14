To enable syntax highlighting for code blocks when converting Markdown to HTML with Pandoc, you need to:

1. **Specify the programming language** after the opening triple backticks in your Markdown file:
````markdown
```python
def hello():
print("Hello, world!")
```
````

2. **Use the `--highlight-style` option** when running Pandoc to choose a highlighting style. For example:
```bash
pandoc input.md -o output.html --highlight-style pygments
```

### Available Highlighting Styles:
Pandoc supports several built-in highlighting styles:
- `pygments` (default, if no style is specified)
- `kate`
- `monochrome`
- `breezedark`
- `haddock`
- `tango`
- `espresso`
- `zenburn`
- `dracula`

### Example Command:
```bash
pandoc myfile.md -o output.html --highlight-style dracula
```

### Requirements:
- Pandoc **automatically includes the necessary CSS** for syntax highlighting in the output HTML.
- If you want to customize the styles, you can extract the CSS using:
```bash
pandoc --print-highlight-style pygments > syntax.css
```
Then include it in your HTML and modify it as needed.

### Alternative: Using a Custom Style
If you have a custom `.theme` file (in KDE-style XML syntax), you can use:
```bash
pandoc --highlight-style my-custom-style.theme ...
```

Now your code blocks will be properly syntax-highlighted in the output HTML! 🎨