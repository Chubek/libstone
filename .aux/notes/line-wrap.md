# Text Formatting: Wrapping, Breaking, Justification & Hyphenation

## Line Wrapping Fundamentals

Line wrapping determines how text flows when it exceeds the available display width. Different strategies serve different purposes in terminal pagers.

### Wrapping Strategy Comparison

| Strategy | Algorithm | Use Case | Pros | Cons |
|----------|-----------|----------|------|------|
| No Wrap | Display as-is, horizontal scroll | Code, logs, tables | Preserves formatting | Requires scrolling |
| Hard Wrap | Break at exact column | Fixed-width display | Predictable layout | Breaks words |
| Soft Wrap | Break at word boundaries | Natural text | Readable | Irregular line lengths |
| Smart Wrap | Context-aware breaking | Mixed content | Flexible | Complex implementation |

### Character Width Categories

| Type | Width | Examples | Handling |
|------|-------|----------|----------|
| ASCII | 1 column | `a-z, A-Z, 0-9` | Direct counting |
| Control | 0 columns | `\t, \n, \r` | Special processing |
| Wide | 2 columns | `中文, 한글, 🚀` | Unicode width detection |
| Zero-width | 0 columns | Combining marks | Skip in width calc |
| Variable | Context-dependent | Tab character | Expand to next tab stop |

## Line Breaking Algorithms

### Character-Based Breaking

```c
typedef struct {
    const char *text;
    size_t start_pos;
    size_t end_pos;
    size_t display_width;
    bool hard_break;
} line_break_t;

line_break_t char_break(const char *text, size_t start, size_t max_width) {
    line_break_t result = {text, start, start, 0, true};
    
    while (result.end_pos < strlen(text) && result.display_width < max_width) {
        int char_width = get_char_display_width(text[result.end_pos]);
        if (result.display_width + char_width > max_width) break;
        
        result.display_width += char_width;
        result.end_pos++;
    }
    
    return result;
}
```

### Word Boundary Breaking

| Break Type | Priority | Description | Example |
|------------|----------|-------------|---------|
| Whitespace | 1 (highest) | Space, tab, newline | `word1 word2` |
| Punctuation | 2 | After punctuation | `sentence. Next` |
| Hyphen | 3 | After existing hyphens | `well-known algorithm` |
| CamelCase | 4 | Between case changes | `parseHTML` → `parse HTML` |
| Emergency | 5 (lowest) | Force break anywhere | Character-level break |

### Word Breaking Implementation

```c
typedef enum {
    BREAK_WHITESPACE = 1,
    BREAK_PUNCTUATION = 2,
    BREAK_HYPHEN = 3,
    BREAK_CAMELCASE = 4,
    BREAK_EMERGENCY = 5
} break_priority_t;

typedef struct {
    size_t position;
    break_priority_t priority;
    bool requires_hyphen;
} break_point_t;
```

### Break Point Detection

| Character Class | Break Before | Break After | Add Hyphen |
|-----------------|--------------|-------------|------------|
| Space/Tab | Yes | No | No |
| Newline | Yes | No | No |
| Period/Comma | No | Yes | No |
| Hyphen/Dash | No | Yes | No |
| Lowercase→Uppercase | Yes | No | No |
| Letter→Digit | Yes | Yes | No |
| Any→Any (Emergency) | Yes | No | Yes |

## Justification Algorithms

### Left Justification (Default)

```c
void justify_left(char *buffer, const char *text, size_t width) {
    size_t text_len = strlen(text);
    size_t spaces_needed = (text_len < width) ? width - text_len : 0;
    
    strcpy(buffer, text);
    for (size_t i = 0; i < spaces_needed; i++) {
        strcat(buffer, " ");
    }
}
```

### Right Justification

```c
void justify_right(char *buffer, const char *text, size_t width) {
    size_t text_len = strlen(text);
    size_t spaces_needed = (text_len < width) ? width - text_len : 0;
    
    // Add leading spaces
    for (size_t i = 0; i < spaces_needed; i++) {
        buffer[i] = ' ';
    }
    strcpy(buffer + spaces_needed, text);
}
```

### Center Justification

```c
void justify_center(char *buffer, const char *text, size_t width) {
    size_t text_len = strlen(text);
    if (text_len >= width) {
        strcpy(buffer, text);
        return;
    }
    
    size_t total_spaces = width - text_len;
    size_t left_spaces = total_spaces / 2;
    size_t right_spaces = total_spaces - left_spaces;
    
    // Add leading spaces
    for (size_t i = 0; i < left_spaces; i++) {
        buffer[i] = ' ';
    }
    
    strcpy(buffer + left_spaces, text);
    
    // Add trailing spaces
    for (size_t i = 0; i < right_spaces; i++) {
        strcat(buffer, " ");
    }
}
```

### Full Justification (Distributed Spacing)

| Distribution Method | Description | Use Case | Quality |
|-------------------|-------------|----------|---------|
| Even Distribution | Equal spaces between all words | General text | Good |
| Proportional | More space between longer gaps | Professional typesetting | Better |
| Priority-based | Prefer certain break points | Context-aware | Best |
| Minimal Variation | Minimize space difference | Uniform appearance | Good |

#### Full Justification Implementation

```c
typedef struct {
    size_t word_start;
    size_t word_end;
    size_t original_spaces;
} word_info_t;

void justify_full(char *buffer, const char *text, size_t width) {
    word_info_t words[MAX_WORDS];
    size_t word_count = parse_words(text, words);
    
    if (word_count <= 1) {
        justify_left(buffer, text, width);
        return;
    }
    
    size_t text_width = calculate_text_width(text);
    size_t total_spaces = width - text_width;
    size_t gaps = word_count - 1;
    
    size_t base_spaces = total_spaces / gaps;
    size_t extra_spaces = total_spaces % gaps;
    
    build_justified_line(buffer, words, word_count, base_spaces, extra_spaces);
}
```

### Justification Quality Metrics

| Metric | Measurement | Good Range | Poor Indicators |
|--------|-------------|------------|-----------------|
| Space Variance | σ² of inter-word spaces | 0-1 | >2 |
| River Detection | Vertical space alignment | <10% | >25% |
| Readability Index | Subjective rating | 7-10 | <5 |
| Hyphen Frequency | Hyphens per 100 words | <5 | >15 |

## Hyphenation Systems

### Hyphenation Approaches

| Method | Accuracy | Speed | Memory | Implementation |
|--------|----------|-------|--------|----------------|
| Dictionary | 95%+ | Fast | High | Hash table lookup |
| Pattern-based | 85-90% | Medium | Medium | TeX-style patterns |
| Rules-based | 70-80% | Fast | Low | Linguistic rules |
| Machine Learning | 90-95% | Slow | High | Neural networks |

### TeX-Style Pattern Hyphenation

```c
typedef struct {
    char pattern[16];
    unsigned char weights[16];
    size_t length;
} hyphen_pattern_t;

// Example patterns for English
hyphen_pattern_t english_patterns[] = {
    {"a1b", {0,1,0}, 3},           // No break between a-b
    {"1ba", {1,0,0}, 3},           // Break before ba
    {"b2l", {0,2,0}, 3},           // Strong no-break b-l
    {"con3", {0,0,0,3}, 4},        // con- prefix
    {"2tion", {0,2,0,0,0}, 5},     // -tion suffix
};
```

### Hyphenation Pattern Weights

| Weight | Meaning | Action | Example |
|--------|---------|--------|---------|
| 0 | Neutral | No preference | Default state |
| 1,3,5... | Odd numbers | Allow break | Syllable boundaries |
| 2,4,6... | Even numbers | Forbid break | Within syllables |
| 8,9 | Very strong | Force/forbid | Compound words |

### Language-Specific Rules

#### English Hyphenation Rules

| Rule Type | Description | Pattern | Example |
|-----------|-------------|---------|---------|
| Prefix | Common prefixes | `pre-`, `un-`, `re-` | `pre-fix` |
| Suffix | Common suffixes | `-ing`, `-tion`, `-ness` | `walk-ing` |
| Double Consonant | Split between doubles | `ll`, `ss`, `tt` | `let-ter` |
| Vowel-Consonant | After vowel before consonant | `VC-CV` | `ta-ble` |
| Compound | Between word parts | Compound detection | `fire-place` |

#### Multi-language Support

| Language | Complexity | Special Rules | Dictionary Size |
|----------|------------|---------------|-----------------|
| English | Medium | Silent letters, compounds | ~50K words |
| German | High | Compound words, case | ~100K words |
| French | Medium | Liaisons, accents | ~60K words |
| Spanish | Low | Phonetic, regular | ~40K words |
| Finnish | High | Agglutination | ~200K+ words |

## Advanced Text Processing

### Unicode and Multi-byte Support

| Character Type | Byte Length | Width Calculation | Break Rules |
|----------------|-------------|-------------------|-------------|
| ASCII (0-127) | 1 byte | 1 column | Standard rules |
| Latin Extended | 2 bytes | 1 column | European rules |
| CJK Characters | 3 bytes | 2 columns | No inter-character breaks |
| Emoji | 4 bytes | 2 columns | Treat as single unit |
| Combining | Variable | 0 columns | Attach to base character |

### Width Calculation Functions

```c
int get_char_display_width(const char *utf8_char) {
    unsigned char first_byte = (unsigned char)utf8_char[0];
    
    // ASCII
    if (first_byte < 0x80) {
        if (first_byte == '\t') return calculate_tab_width();
        if (first_byte < 0x20) return 0;  // Control characters
        return 1;
    }
    
    // Multi-byte UTF-8
    uint32_t codepoint = utf8_to_codepoint(utf8_char);
    
    // Wide characters (CJK, etc.)
    if (is_wide_character(codepoint)) return 2;
    
    // Combining characters
    if (is_combining_character(codepoint)) return 0;
    
    // Default
    return 1;
}
```

### Tab Expansion

| Tab Type | Behavior | Calculation | Use Case |
|----------|----------|-------------|----------|
| Fixed (8) | Every 8 columns | `8 - (pos % 8)` | Traditional |
| Fixed (4) | Every 4 columns | `4 - (pos % 4)` | Programming |
| Variable | Custom stops | Lookup table | Specialized |
| Smart | Context-aware | Analyze content | IDE-like |

### Tab Stop Implementation

```c
typedef struct {
    size_t *stops;
    size_t count;
    size_t default_width;
} tab_stops_t;

size_t calculate_tab_width(tab_stops_t *tabs, size_t current_pos) {
    // Find next tab stop
    for (size_t i = 0; i < tabs->count; i++) {
        if (tabs->stops[i] > current_pos) {
            return tabs->stops[i] - current_pos;
        }
    }
    
    // Use default tab width
    return tabs->default_width - (current_pos % tabs->default_width);
}
```

## Performance Optimization

### Caching Strategies

| Cache Type | What's Cached | Hit Rate | Memory Cost |
|------------|---------------|----------|-------------|
| Line Breaks | Break point positions | 80-90% | Low |
| Word Boundaries | Word start/end positions | 70-80% | Medium |
| Hyphenation | Syllable patterns | 90-95% | High |
| Character Widths | Unicode width lookups | 95%+ | Low |

### Break Point Caching

```c
typedef struct {
    size_t line_hash;
    size_t width;
    break_point_t *breaks;
    size_t break_count;
} break_cache_entry_t;

typedef struct {
    break_cache_entry_t *entries;
    size_t capacity;
    size_t size;
} break_cache_t;
```

### Memory vs Speed Trade-offs

| Approach | Memory Usage | Processing Speed | Update Cost |
|----------|--------------|------------------|-------------|
| On-demand | Low | Slow | None |
| Pre-calculated | High | Fast | High |
| Lazy Evaluation | Medium | Medium | Medium |
| Hybrid Cache | Medium-High | Fast | Low-Medium |

## Quality Metrics and Testing

### Text Layout Quality Assessment

| Metric | Formula | Target Range | Measurement |
|--------|---------|--------------|-------------|
| Line Length Variance | `σ²(line_lengths)` | <10% of avg | Standard deviation |
| Hyphen Density | `hyphens/total_breaks` | <0.1 | Ratio |
| Word Spacing | `avg_space_width` | 1.0 ± 0.3 | Relative to normal |
| River Score | `vertical_alignment` | <0.2 | Pattern analysis |

### Test Cases for Validation

| Test Category | Examples | Expected Behavior |
|---------------|----------|-------------------|
| Edge Cases | Empty lines, single words | Graceful handling |
| Unicode | Mixed scripts, emojis | Correct width calculation |
| Long Words | URLs, compound words | Appropriate breaking |
| Formatting | Code blocks, tables | Preserve structure |
| Performance | Large files, repeated text | Acceptable speed |

### Regression Testing

```c
typedef struct {
    const char *input;
    size_t width;
    const char *expected_output;
    const char *description;
} layout_test_case_t;

layout_test_case_t test_cases[] = {
    {
        "This is a test sentence.",
        10,
        "This is a\ntest\nsentence.",
        "Basic word wrapping"
    },
    {
        "verylongwordthatcannotbebroken",
        10, 
        "verylongwo-\nrdthatcann-\notbebroken",
        "Emergency hyphenation"
    },
    // ... more test cases
};
```

## Implementation Example: Complete Line Formatter

```c
typedef struct {
    char *content;
    size_t width;
    size_t capacity;
    bool justified;
    bool hyphenated;
} formatted_line_t;

typedef struct {
    formatted_line_t *lines;
    size_t count;
    size_t capacity;
} formatted_text_t;

formatted_text_t* format_text(const char *input, 
                             size_t line_width,
                             justification_t justify,
                             bool enable_hyphenation) {
    formatted_text_t *result = allocate_formatted_text();
    
    const char *pos = input;
    while (*pos) {
        // Find optimal break point
        break_point_t break_pt = find_break_point(pos, line_width, enable_hyphenation);
        
        // Extract line content
        char line_content[MAX_LINE_LENGTH];
        extract_line(line_content, pos, break_pt);
        
        // Apply justification
        char justified_line[MAX_LINE_LENGTH];
        apply_justification(justified_line, line_content, line_width, justify);
        
        // Add to result
        add_formatted_line(result, justified_line);
        
        pos += break_pt.consumed_chars;
    }
    
    return result;
}
```

This comprehensive guide covers all aspects of text formatting in terminal pagers, from basic line wrapping to sophisticated hyphenation algorithms and quality metrics.
