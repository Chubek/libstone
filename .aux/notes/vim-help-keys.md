# Searching Neovim Help Documentation

Neovim's help system (accessed with `:h` or `:help`) is powerful but can be overwhelming at first. Here's how to search it effectively:

## Basic Help Navigation

1. **Open help**: `:h` or `:help`
2. **Search for a topic**: `:h topic` (e.g., `:h options`)

## Advanced Search Techniques

### 1. Using tags
```vim
:h helpgrep  " Search help files for a pattern
:helpgrep window
:copen       " Open quickfix window with results
```

### 2. Tab completion
```vim
:h insert<Tab>  " Shows all help topics starting with "insert"
```

### 3. Special prefixes
```vim
:h 'number'     " Search for an option (single quotes)
:h i_<Esc>      " Search for insert mode mapping
:h v:count      " Search for v: variables
:h /pattern     " Search for pattern syntax
:h function()   " Search for functions
```

### 4. Contextual help
```vim
K              " With cursor on a word in normal mode, opens help for it
Ctrl-]         " Jump to tag under cursor in help
Ctrl-t         " Jump back from tag
```

### 5. Help window navigation
```vim
:help help-context   " Learn how to navigate help
:help help-summary   " Overview of help system
```

## Useful Help Topics to Know

```vim
:h quickref         " Vim quick reference
:h nvim-features    " Neovim-specific features
:h options          " All configuration options
:h key-notation     " How keys are represented
:h map-modes        " About key mappings
```

## Tips for Effective Searching

1. Many topics have subtopics - try `:h options.txt` to see the full options section
2. Use `:h index` to see the main help index
3. When you find a useful section, bookmark it with `:h mark`
4. For Neovim-specific features, look for `nvim-` prefixes in help topics

Would you like more specific examples for any particular help topic?