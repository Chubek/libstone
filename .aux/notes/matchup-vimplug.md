# Using vim-matchup: A Complete Guide

vim-matchup is a powerful Vim plugin that enhances bracket, tag, and keyword matching. Here's how to use it effectively:

## Basic Usage

1. **Automatic Matching**:
   - When your cursor is on `{`, `}`, `(`, `)`, `[`, `]`, `<`, `>`, or HTML/XML tags, the matching delimiter will be highlighted
   - Works with many languages including C, Python, HTML, LaTeX, etc.

2. **Navigation**:
   - `%` - Jump between matching delimiters (enhanced version of Vim's built-in `%`)
- `[%` - Jump to previous matching delimiter
- `]%` - Jump to next matching delimiter

## Advanced Features

### 1. Text Objects
- `da%` - Delete around matching delimiters
- `ci%` - Change inside matching delimiters
- `ya%` - Yank around matching delimiters

### 2. Visual Mode
- Select between matching delimiters with `v%`

### 3. Off-screen Matches
- If the match is off-screen, vim-matchup can show it in a popup or status line
- Configure with:
```vim
let g:matchup_matchparen_offscreen = {'method': 'popup'}
```

## Configuration

Add these to your `.vimrc` or `init.vim`:

```vim
" Enable vim-matchup
let g:matchup_enabled = 1

" Highlight settings
let g:matchup_matchparen_highlight = 1
let g:matchup_matchparen_deferred = 1  " Better performance
let g:matchup_matchparen_timeout = 300 " Timeout in ms

" Custom highlight colors
highlight MatchParen gui=bold guibg=NONE guifg=red
highlight MatchWord gui=underline guibg=NONE guifg=NONE

" Work with motion (like `d%`)
let g:matchup_motion_enabled = 1

" Work with text objects (like `ci%`)
let g:matchup_text_obj_enabled = 1
```

## Troubleshooting

If matches aren't highlighting:
1. Check if syntax highlighting is enabled (`:syntax on`)
2. Verify the plugin is loaded (`:scriptnames`)
3. Check for conflicts with other plugins
4. Try increasing timeout:
   ```vim
   let g:matchup_matchparen_timeout = 500
   ```

## Customization

For specific filetypes:
```vim
" Disable for Markdown
autocmd FileType markdown let b:matchup_enabled = 0

" Adjust matching for LaTeX
autocmd FileType tex let b:matchup_delim_noskips = 1
```

## Key Customization

Remap navigation keys:
```vim
nmap <silent> <leader>j <plug>(matchup-%)  " Jump to match
nmap <silent> <leader>k <plug>(matchup-[%) " Jump to previous
nmap <silent> <leader>l <plug>(matchup-]%) " Jump to next
```

vim-matchup provides much more sophisticated matching than Vim's built-in `matchpairs`, especially for complex languages and nested structures. The plugin will automatically detect and handle language-specific matching patterns.