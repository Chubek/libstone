function __stone_error
    printf 'stone: %s\n' "$argv" >&2
    return 2
end

function __stone_git
    # Always honor the selected checkout, not a caller's temporary Git index
    # or work-tree override. Ordinary Git user/repository config still applies.
    command env -u GIT_DIR -u GIT_WORK_TREE -u GIT_INDEX_FILE -u GIT_COMMON_DIR \
        -u GIT_PREFIX -u GIT_OBJECT_DIRECTORY -u GIT_ALTERNATE_OBJECT_DIRECTORIES \
        git $argv
end

function __stone_revroot -a dir
    __stone_git -C "$dir" rev-parse --show-toplevel 2>/dev/null | string collect
end

function __stone_is_root -a dir
    for marker in cornerstone firestone commissary
        if not test -d "$dir/$marker"; and not __stone_git -C "$dir" cat-file -e "HEAD:$marker" 2>/dev/null
            return 1
        end
    end
    return 0
end

function __stone_root
    if set -q LIBSTONE_ROOT[1]; and test -n "$LIBSTONE_ROOT[1]"
        set -l chosen (path resolve -- "$LIBSTONE_ROOT[1]" | string collect)
        set -l top
        if test -n "$chosen"
            set top (__stone_revroot "$chosen")
        end
        if test -n "$top"; and test "$top" = "$chosen"; and __stone_is_root "$chosen"
            printf '%s\n' "$chosen"
            return
        end
        __stone_error 'LIBSTONE_ROOT must point to a libstone Git checkout root'
        return
    end
    set -l dir (pwd -P | string collect)
    while test "$dir" != /
        if test -e "$dir/.git"
            set -l top (__stone_revroot "$dir")
            if test "$top" = "$dir"; and __stone_is_root "$dir"
                printf '%s\n' "$dir"
                return
            end
        end
        set dir (path dirname -- "$dir" | string collect)
    end
    __stone_error 'not inside libstone; set -gx LIBSTONE_ROOT /path/to/libstone'
end

function __stone_under -a root candidate
    # The trailing slash prevents sibling prefix matches, without globbing.
    test (string sub -s 1 -l (string length -- "$root/") -- "$candidate/") = "$root/"
end

function __stone_here -a root
    set -l here (pwd -P | string collect)
    if __stone_under "$root" "$here"
        printf '%s\n' "$here"
    else
        printf '%s\n' "$root"
    end
end

function __stone_shelves -a root
    for shelf in "$root"/*/
        set -l name (path basename -- "$shelf")
        if string match -qi -- '*stone' "$name"; or test "$name" = commissary
            printf '%s\n' "$shelf"
        end
    end
end

function __stone_target -a root query mode
    set -l guess
    if string match -q -- '/*' "$query"
        set guess "$query"
    else if contains -- "$query" . ..
        set guess "$PWD/$query"
    else if string match -q -- './*' "$query"; or string match -q -- '../*' "$query"
        set guess "$PWD/$query"
    else if test -e "$root/$query"; or test -L "$root/$query"
        set guess "$root/$query"
    else
        # A shorthand may also have a suffix, e.g. tilly/Marble.md.
        set -l parts (string split -m 1 / -- "$query")
        set -l matches
        for shelf in (__stone_shelves "$root")
            for child in "$shelf"*/
                if test (string lower -- (path basename -- "$child")) = (string lower -- "$parts[1]")
                    set -a matches "$child"
                end
            end
        end
        if test (count $matches) -gt 1
            __stone_error "ambiguous target '$parts[1]'; use a repository-relative path:"
            for match in $matches
                printf '  %s\n' (string replace -- "$root/" '' "$match") >&2
            end
            return 2
        else if test (count $matches) = 1
            set guess "$matches[1]$parts[2]"
        else
            set guess (__stone_here "$root" | string collect)/"$query"
        end
    end
    set -l resolved (path resolve -- "$guess" | string collect)
    if not test -e "$resolved"
        if test "$mode" != edit; or test -L "$guess"; or not test -d (path dirname -- "$resolved")
            __stone_error "not found: $query"
            return
        end
    end
    if not __stone_under "$root" "$resolved"
        __stone_error "target is outside the libstone checkout: $query"
        return
    end
    printf '%s\n' "$resolved"
end

function __stone_dirs -a folder order
    if not test -d "$folder"
        __stone_error 'dirs needs a directory'
        return
    end
    switch "$order"
        case name
            command find "$folder" -mindepth 1 -maxdepth 1 -type d ! -name .git -printf '%f\0' | \
                command env LC_ALL=C sort -z | while read -lz record
                    string escape -- "$record"
                end
        case mtime size
            if test "$order" = mtime
                command find "$folder" -mindepth 1 -maxdepth 1 -type d ! -name .git -printf '%T@\t%f\0'
            else
                command find "$folder" -mindepth 1 -maxdepth 1 -type d ! -name .git \
                    -exec du -sk --count-links --null -- '{}' +
            end | command env LC_ALL=C sort -z -k1,1nr -k2 | while read -lz record
                set -l columns (string split -m 1 \t -- "$record")
                if test "$order" = size
                    printf '%s KiB\t%s\n' "$columns[1]" (string escape -- (path basename -- "$columns[2]"))
                else
                    printf '%s\t%s\n' (command date -d "@$columns[1]" '+%Y-%m-%d %H:%M') \
                        (string escape -- "$columns[2]")
                end
            end
        case '*'
            __stone_error 'use --sort name, --sort mtime, or --sort size'
    end
end

function __stone_open -a action
    set -e argv[1]
    if test "$action" = edit
        set -l editor nvim
        if set -q VISUAL[1]; and test -n "$VISUAL[1]"
            set editor $VISUAL
        else if set -q EDITOR[1]; and test -n "$EDITOR[1]"
            set editor $EDITOR
        else if not command -q nvim
            set editor vi
        end
        command $editor $argv
    else
        if set -q PAGER[1]; and test -n "$PAGER[1]"
            command $PAGER $argv
        else if isatty stdout; and command -q less
            command less -F -X -- $argv
        else
            command cat -- $argv
        end
    end
end

function __stone_patch -a root action
    set -e argv[1..2]
    if not contains -- "$action" stat check apply am
        __stone_error 'usage: stone patch {stat|check|apply|am} PATCH [...]'
        return
    end
    if not set -q argv[1]
        __stone_error 'provide at least one patch file'
        return
    end
    set -l patches
    for patch in $argv
        set -l real (path resolve -- "$patch" | string collect)
        if not test -f "$real"
            __stone_error "not a regular patch file: $patch"
            return
        end
        set -a patches "$real"
    end
    switch "$action"
        case stat check
            __stone_git -C "$root" apply --"$action" -- $patches
        case apply
            __stone_git -C "$root" apply --check -- $patches; or return
            __stone_git -C "$root" apply -- $patches
        case am
            set -l dirty (__stone_git -C "$root" status --porcelain --untracked-files=no | string collect)
            if test -n "$dirty"
                __stone_error 'git am requires a clean tracked working tree and index'
                return
            end
            if not __stone_git -C "$root" am -- $patches
                printf 'If git am started a session, resolve it with git am --continue or git am --abort in %s.\n' "$root" >&2
                return 1
            end
    end
end

function __stone_help
    printf '%s\n' \
        'stone root                            Print the checkout root' \
        'stone cd [TARGET]                     Jump there (no target: root)' \
        'stone components                      List checked-out components' \
        'stone ls [TARGET]                     List entries with directories first' \
        'stone dirs [--sort name|mtime|size] [TARGET]' \
        'stone files [TARGET]                  List Git-tracked files' \
        'stone grep TEXT [TARGET]              Search tracked files (literal text)' \
        'stone info [TARGET]                   Show branch, commit and build/doc files' \
        'stone status [TARGET] | diff [TARGET]  Show scoped status or unstaged diff' \
        'stone page FILE [...] | readme [TARGET]' \
        'stone edit TARGET [...]               Open in $VISUAL, $EDITOR or nvim' \
        'stone make TARGET [GOAL ...]            Run that component’s Makefile' \
        'stone patch {stat|check|apply|am} PATCH [...]' \
        'TARGET: libstone-relative path, component shorthand, ./local path, or absolute path.'
end

function stone --description 'Navigate and work in a libstone checkout'
    set -l op "$argv[1]"
    if contains -- "$op" '' help -h --help
        __stone_help
        return
    end
    set -e argv[1]
    set -l root (__stone_root | string collect)
    test -n "$root"; or return 2
    switch "$op"
        case root components
            if set -q argv[1]
                __stone_error "usage: stone $op"
                return
            end
            if test "$op" = root
                printf '%s\n' "$root"
            else
                for shelf in (__stone_shelves "$root")
                    printf '%s\n' (path basename -- "$shelf")
                    for child in "$shelf"*/
                        printf '%s\n' (string replace -- "$root/" '' (string trim -r -c / -- "$child"))
                    end
                end
            end
            return 0
        case patch
            __stone_patch "$root" $argv
            return $status
        case edit page
            if not set -q argv[1]
                __stone_error "usage: stone $op TARGET [...]"
                return
            end
            set -l paths
            for operand in $argv
                set -l resolved (__stone_target "$root" "$operand" "$op" | string collect)
                test -n "$resolved"; or return 2
                if test "$op" = page; and not test -f "$resolved"
                    __stone_error "not a regular file: $operand"
                    return
                end
                set -a paths "$resolved"
            end
            __stone_open "$op" $paths
            return $status
        case cd dirs ls files grep info status diff readme make
        case '*'
            __stone_error "unknown command: $op (try stone help)"
            return
    end

    set -l sort_order name
    set -l needle
    if test "$op" = dirs
        if test "$argv[1]" = --sort; and test (count $argv) -ge 2
            set sort_order "$argv[2]"
            set -e argv[1..2]
        else if string match -q -- '--sort=*' "$argv[1]"
            set sort_order (string replace -- '--sort=' '' "$argv[1]")
            set -e argv[1]
        end
    else if test "$op" = grep
        if not set -q argv[1]
            __stone_error 'usage: stone grep TEXT [TARGET]'
            return
        end
        set needle "$argv[1]"
        set -e argv[1]
    end
    set -l target
    if set -q argv[1]
        set target (__stone_target "$root" "$argv[1]" | string collect)
        test -n "$target"; or return 2
        set -e argv[1]
    else if test "$op" = cd
        set target "$root"
    else if test "$op" = make
        __stone_error 'usage: stone make TARGET [GOAL ...]'
        return
    else
        set target (__stone_here "$root" | string collect)
    end
    if test "$op" != make; and set -q argv[1]
        __stone_error "too many arguments to stone $op"
        return
    end
    set -l scope .
    if test "$target" != "$root"
        set scope (string replace -- "$root/" '' "$target" | string collect)
    end
    switch "$op"
        case cd
            cd -- "$target"
        case ls
            command ls -lah --group-directories-first -- "$target"
        case dirs
            __stone_dirs "$target" "$sort_order"
        case files
            __stone_git -C "$root" --literal-pathspecs ls-files --full-name -- "$scope"
        case grep
            __stone_git -C "$root" --literal-pathspecs grep -n -F -e "$needle" -- "$scope"
        case status
            __stone_git -C "$root" --literal-pathspecs status --short --branch -- "$scope"
        case diff
            __stone_git -C "$root" --literal-pathspecs diff -- "$scope"
        case info
            printf 'Root: %s\nTarget: %s\n' "$root" "$target"
            __stone_git -C "$root" log -1 --format='Commit: %h %s%nRefs: %D'
            for guide in README.md README Makefile CMakeLists.txt Marble.md Tilly.asdl
                if test -f "$target/$guide"
                    printf '  %s\n' "$guide"
                end
            end
            return 0
        case readme
            for guide in README.md README README.rst
                if test -f "$target/$guide"
                    set -l readme (__stone_target "$root" "$target/$guide" | string collect)
                    test -n "$readme"; or return 2
                    __stone_open page "$readme"
                    return $status
                end
            end
            __stone_error "no README in $target"
        case make
            if not test -f "$target/Makefile"; and not test -f "$target/makefile"; and not test -f "$target/GNUmakefile"
                __stone_error "no Makefile in $target"
                return
            end
            command make -C "$target" -- $argv
    end
end
