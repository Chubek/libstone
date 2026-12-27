if {$kind ne "action-v2"} { error "wrong action protocol" }
# A minimal fixture; a production Xtl action can parse model_json.
if {[string first {"remaining":"x"} $model_json] >= 0} {
    puts -nonewline {{"ok":true,"consume":1,"word":"x","text":"X","state":{"seen":true}}}
} else {
    puts -nonewline {{"ok":false}}
}
