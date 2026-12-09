function __stone_completion_start
    test (count (commandline -opc)) -eq 1
end

function __stone_completion_op -a op
    set -l words (commandline -opc)
    test "$words[2]" = "$op"
end

function __stone_completion_at -a op position
    set -l words (commandline -opc)
    test "$words[2]" = "$op"; and test (count $words) -eq "$position"
end

function __stone_completion_target
    set -l tok (commandline -ct)
    # Local or absolute paths use Fish's normal file completion.
    if string match -qr -- '^(\./|\.\./|/)' "$tok"
        return
    end
    if not string match -q '*/*' -- "$tok"
        for component in (stone components 2>/dev/null)
            printf '%s\t%s\n' "$component" 'libstone directory'
            if string match -q '*/*' -- "$component"
                printf '%s\t%s\n' (path basename -- "$component") "$component"
            end
        end
        return
    end
    set -l root (stone root 2>/dev/null | string collect)
    test -n "$root"; or return
    set -l parent (path dirname -- "$tok")
    if string match -q '*/' -- "$tok"
        set parent (string trim -r -c / -- "$tok")
    end
    set -l folder (__stone_target "$root" "$parent" 2>/dev/null | string collect)
    test -d "$folder"; or return
    for child in "$folder"/*
        set -l name (path basename -- "$child" | string collect)
        if test -d "$child"
            printf '%s/%s/\tDirectory\n' "$parent" "$name"
        else
            printf '%s/%s\tFile\n' "$parent" "$name"
        end
    end
end

function __stone_completion_maybe_target
    set -l words (commandline -opc)
    switch "$words[2]"
        case cd ls files info status diff readme make
            test (count $words) -eq 2
        case grep
            test (count $words) -eq 3
        case page edit
            return 0
        case dirs
            switch (count $words)
                case 2
                    return 0
                case 3
                    string match -q -- '--sort=*' "$words[3]"
                case 4
                    test "$words[3]" = --sort
                case '*'
                    return 1
            end
        case '*'
            return 1
    end
end

function __stone_completion_local
    __stone_completion_maybe_target; or return 1
    string match -qr -- '^(\.|/)' (commandline -ct)
end

complete -c stone -f
complete -c stone -n '__stone_completion_start' -a help -d 'Show commands'
complete -c stone -n '__stone_completion_start' -a root -d 'Print the checkout root'
complete -c stone -n '__stone_completion_start' -a cd -d 'Jump to a component'
complete -c stone -n '__stone_completion_start' -a components -d 'List checked-out components'
complete -c stone -n '__stone_completion_start' -a ls -d 'List entries, directories first'
complete -c stone -n '__stone_completion_start' -a dirs -d 'List or sort child directories'
complete -c stone -n '__stone_completion_start' -a files -d 'List tracked files'
complete -c stone -n '__stone_completion_start' -a grep -d 'Search tracked files'
complete -c stone -n '__stone_completion_start' -a info -d 'Show checkout and build information'
complete -c stone -n '__stone_completion_start' -a status -d 'Show Git status'
complete -c stone -n '__stone_completion_start' -a diff -d 'Show unstaged changes'
complete -c stone -n '__stone_completion_start' -a page -d 'Page a source file'
complete -c stone -n '__stone_completion_start' -a readme -d 'Page a component README'
complete -c stone -n '__stone_completion_start' -a edit -d 'Open paths in your editor'
complete -c stone -n '__stone_completion_start' -a make -d 'Run a component Makefile'
complete -c stone -n '__stone_completion_start' -a patch -d 'Inspect or apply patches'

complete -c stone -n '__stone_completion_maybe_target' -a '(__stone_completion_target)'
complete -c stone -n '__stone_completion_local' -F
complete -c stone -n '__stone_completion_op dirs' -l sort -r -a 'name mtime size'
complete -c stone -n '__stone_completion_at patch 2' -a 'stat check apply am'
complete -c stone -n '__stone_completion_op patch; and not __stone_completion_at patch 2' -F
