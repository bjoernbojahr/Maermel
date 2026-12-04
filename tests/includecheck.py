# Märmel – SFZ Sample Player
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# includecheck.py – einfache "include what you use"-Prüfung für die Standardbibliothek (seit 1.0.4):
# Welche Datei nutzt ein std-Symbol, ohne den passenden Header selbst einzubinden? Funktioniert sie nur, weil ein
# anderer Header ihn zufällig mitbringt, kann sie nach einer Änderung an diesem Header oder mit einem anderen Compiler
# (Xcode 13, Visual Studio) plötzlich nicht mehr übersetzen.
# Eine .cpp darf sich auf ihren eigenen Header verlassen (Foo.cpp auf Foo.h).
# Die Liste der Symbole unten ist bewusst einfach gehalten und deckt ab, was Märmel nutzt; bei neuen std-Funktionen
# ergänzen. Keine Meldung = alles sauber (Rückgabewert 0).
#
# Aufruf im Projektordner:  python3 tests/includecheck.py Source   und   python3 tests/includecheck.py tests
import re, sys, os
MAP = {
 'vector':['std::vector'], 'string':['std::string','std::to_string','std::getline','std::stoi','std::stod'],
 'array':['std::array'], 'memory':['std::unique_ptr','std::shared_ptr','std::make_unique','std::make_shared','std::weak_ptr'],
 'atomic':['std::atomic'], 'functional':['std::function'],
 'algorithm':['std::min','std::max','std::sort','std::fill','std::find','std::find_if','std::all_of','std::any_of','std::none_of',
              'std::copy','std::reverse','std::clamp','std::lower_bound','std::upper_bound','std::remove_if','std::remove','std::count',
              'std::count_if','std::stable_sort','std::equal','std::max_element','std::min_element','std::transform','std::unique','std::replace'],
 'map':['std::map'], 'set':['std::set'], 'unordered_map':['std::unordered_map'], 'unordered_set':['std::unordered_set'],
 'utility':['std::pair','std::move','std::swap','std::make_pair','std::forward'],
 'cstdint':['int8_t','int16_t','int32_t','int64_t','uint8_t','uint16_t','uint32_t','uint64_t'],
 'cstring':['std::memcpy','std::memcmp','std::memset','std::strlen','std::strcmp','std::strncmp','std::memmove'],
 'fstream':['std::ifstream','std::ofstream','std::fstream'], 'sstream':['std::stringstream','std::ostringstream','std::istringstream'],
 'limits':['std::numeric_limits'],
 'cmath':['std::sqrt','std::pow','std::exp','std::exp2','std::log','std::log2','std::log10','std::sin','std::cos','std::tan',
          'std::fabs','std::floor','std::ceil','std::round','std::lround','std::llround','std::fmod','std::isfinite','std::isnan',
          'std::ldexp','std::cbrt','std::copysign','std::tanh','std::atan'],
 'cstdio':['std::printf','std::fprintf','std::snprintf','std::fopen','std::fclose'],
 'cstdlib':['std::strtoll','std::strtod','std::strtol','std::strtoul','std::atoi','std::getenv','std::exit'],
 'cctype':['std::isdigit','std::isalpha','std::isspace','std::tolower','std::toupper','std::isalnum','std::isxdigit'],
 'mutex':['std::mutex','std::lock_guard','std::unique_lock'], 'thread':['std::thread'], 'chrono':['std::chrono'],
 'deque':['std::deque'], 'list':['std::list'], 'tuple':['std::tuple','std::tie'], 'optional':['std::optional'],
 'numeric':['std::accumulate','std::iota'], 'stdexcept':['std::runtime_error','std::invalid_argument','std::out_of_range','std::logic_error'],
 'exception':['std::exception'], 'new':['std::bad_alloc','std::nothrow'], 'iterator':['std::begin','std::end','std::back_inserter','std::distance','std::next','std::prev'],
 'initializer_list':['std::initializer_list'], 'type_traits':['std::is_same','std::enable_if','std::is_integral'],
}
def strip(text):
    text = re.sub(r'/\*.*?\*/', ' ', text, flags=re.S)
    text = re.sub(r'//[^\n]*', ' ', text)
    text = re.sub(r'"(\\.|[^"\\])*"', '""', text)
    return text
def includes(text): return set(re.findall(r'#\s*include\s*<([^>]+)>', text))
root = sys.argv[1]
found = False
for dirpath, _, files in os.walk(root):
    for f in sorted(files):
        if not f.endswith(('.h', '.cpp')): continue
        p = os.path.join(dirpath, f); raw = open(p, encoding='utf-8', errors='replace').read()
        inc = includes(raw)
        if f.endswith('.cpp'):
            own = p[:-4] + '.h'
            if os.path.exists(own): inc |= includes(open(own, encoding='utf-8', errors='replace').read())
        code = strip(raw)
        missing = {}
        for hdr, syms in MAP.items():
            if hdr in inc: continue
            # <cstdint>: auch <stdint.h> zählt nicht – wir wollen <cstdint>
            for s in syms:
                pat = r'(?<![\w:])' + re.escape(s) + r'\b' if not s.startswith('std::') else re.escape(s) + r'(?![\w])'
                if re.search(pat, code):
                    missing.setdefault(hdr, []).append(s.replace('std::',''))
        if missing:
            found = True
            print(os.path.relpath(p, root) + ': ' + '; '.join('<%s> (%s)' % (h, ', '.join(sorted(set(v))[:4])) for h, v in sorted(missing.items())))
sys.exit(1 if found else 0)
