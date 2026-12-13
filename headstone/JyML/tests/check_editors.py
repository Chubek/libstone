"""Test the shipped syntax files without touching the user's editor settings."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile


ROOT = Path(__file__).resolve().parents[1]


def main():
    with tempfile.TemporaryDirectory(dir=ROOT / 'build', prefix='editors-') as name:
        work = Path(name)
        source = work / 'sample.jyml'
        source.write_text('(* outer (* inner *) end *)\n'
                          'let view = html {<p title="${"name"}">${42}</p>};;\n'
                          'let sel = css { p#selected };;\n'
                          'let xp = xpath { count(.//p) };;\n', encoding='utf-8')
        env = dict(os.environ, JYML_NVIM=str(ROOT / 'addons/neovim'))
        editor = subprocess.run(
            ['nvim', '--headless', '-u', 'NONE', '-i', 'NONE',
             '--cmd', 'lua vim.opt.runtimepath:prepend(vim.env.JYML_NVIM)',
             '--cmd', 'filetype plugin on', '--cmd', 'syntax on', source,
             '+lua assert(vim.bo.filetype == "jyml" and vim.b.current_syntax == "jyml")',
             '+lua assert(vim.bo.commentstring == "(* %s *)")',
             '+lua assert(vim.fn.synIDattr(vim.fn.synID(1,12,1), "name") == "jymlComment")',
             '+lua assert(vim.fn.synIDattr(vim.fn.synID(3,20,1), "name") == "jymlCssSelector")',
             '+qa!'],
            cwd=work, env=env, check=True, capture_output=True, timeout=20,
        )
        assert not editor.stderr, editor.stderr.decode()
        syntax_dir = work / 'bat-config/syntaxes'
        syntax_dir.mkdir(parents=True)
        shutil.copy2(ROOT / 'addons/bat/JyML.sublime-syntax', syntax_dir)
        env.update(BAT_CONFIG_DIR=str(syntax_dir.parent), BAT_CACHE_PATH=str(work / 'bat-cache'))
        subprocess.run(['bat', 'cache', '--build'], cwd=work, env=env, check=True,
                       capture_output=True, timeout=30)
        languages = subprocess.check_output(['bat', '--list-languages'], cwd=work, env=env, timeout=20)
        assert b'JyML:jyml' in languages.replace(b' ', b''), languages
        highlighted = subprocess.check_output(
            ['bat', '--color=always', '--style=plain', source], cwd=work, env=env, timeout=20,
        )
        assert b'\x1b[' in highlighted and b'#selected' in highlighted, highlighted
    print('JyML Neovim and bat syntax tests passed')


if __name__ == '__main__':
    main()
