#include "typography.hpp"
#include <SheenBidi/SheenBidi.h>
#include <hb-ot.h>
#include <utf8proc.h>
#include <limits>
#include <stdexcept>
#include <algorithm>
#include <map>
#include <set>
#include <fstream>
#include <filesystem>
#include <cstdlib>
#include <sstream>
#include <postscript/dvi.hpp>
#include "../core/hyphenation.h"
#ifdef QUOINSTONE_HAS_ICU
#include <unicode/ubrk.h>
#include <unicode/utext.h>
#endif

namespace quoinstone::document::typography {
namespace {
std::size_t decode(std::string_view text, std::size_t offset, utf8proc_int32_t& code) {
    const auto length = utf8proc_iterate(
        reinterpret_cast<const utf8proc_uint8_t*>(text.data() + offset), text.size() - offset, &code);
    if (length <= 0) throw std::runtime_error("invalid UTF-8 in layout");
    return static_cast<std::size_t>(length);
}
}

Font open_font(const char* path, int scale) {
    Font font(nullptr, hb_font_destroy);
    std::unique_ptr<hb_blob_t, decltype(&hb_blob_destroy)> blob(hb_blob_create_from_file_or_fail(path), hb_blob_destroy);
    if (!blob) return font;
    std::unique_ptr<hb_face_t, decltype(&hb_face_destroy)> face(hb_face_create(blob.get(), 0), hb_face_destroy);
    if (!hb_face_get_glyph_count(face.get())) return font;
    font.reset(hb_font_create(face.get()));
    if (font.get() == hb_font_get_empty()) return Font(nullptr, hb_font_destroy);
    hb_ot_font_set_funcs(font.get());
    if (scale > 0) hb_font_set_scale(font.get(), scale, scale);
    return font;
}

struct BidiParagraph::Impl {
    using Algorithm=std::unique_ptr<const _SBAlgorithm,decltype(&SBAlgorithmRelease)>;
    using Paragraph=std::unique_ptr<const _SBParagraph,decltype(&SBParagraphRelease)>;
    std::string text;
    std::size_t base;
    Algorithm algorithm{nullptr,SBAlgorithmRelease};
    std::vector<Paragraph> paragraphs;
    Impl(std::string_view input,std::size_t start):text(input),base(start){
        if(text.size()>static_cast<std::size_t>(std::numeric_limits<SBInteger>::max())||
           text.size()>std::numeric_limits<std::size_t>::max()-base)
            throw std::length_error("bidi paragraph too long");
        for(std::size_t i=0;i<text.size();){utf8proc_int32_t cp;i+=decode(text,i,cp);}
        if(text.empty())return;
        SBCodepointSequence sequence{SBStringEncodingUTF8,text.data(),text.size()};
        algorithm.reset(SBAlgorithmCreate(&sequence));
        if(!algorithm)throw std::runtime_error("Unicode bidi resolution failed");
        for(std::size_t offset=0;offset<text.size();){
            Paragraph paragraph(SBAlgorithmCreateParagraph(algorithm.get(),offset,text.size()-offset,SBLevelDefaultLTR),SBParagraphRelease);
            if(!paragraph)throw std::runtime_error("Unicode bidi paragraph resolution failed");
            auto length=SBParagraphGetLength(paragraph.get());
            if(!length||length>text.size()-offset)throw std::runtime_error("invalid Unicode bidi paragraph");
            paragraphs.push_back(std::move(paragraph));offset+=length;
        }
    }
};
BidiParagraph::BidiParagraph(std::string_view text,std::size_t base):impl_(std::make_unique<Impl>(text,base)){}
BidiParagraph::~BidiParagraph()=default;
BidiLine BidiParagraph::line(std::size_t start,std::size_t length)const{
    const auto& p=*impl_;
    if(start<p.base||start-p.base>p.text.size()||length>p.text.size()-(start-p.base))
        throw std::out_of_range("bidi line outside paragraph");
    BidiLine result{{},false};
    if(!length)return result;
    const auto first=start-p.base,last=first+length;
    auto boundary=[&](size_t offset){return offset==p.text.size()||(static_cast<unsigned char>(p.text[offset])&0xc0)!=0x80;};
    if(!boundary(first)||!boundary(last))throw std::invalid_argument("bidi line splits UTF-8 scalar");
    for(std::size_t offset=0;const auto& paragraph:p.paragraphs){
        auto end=offset+SBParagraphGetLength(paragraph.get());
        auto a=std::max(offset,first),z=std::min(end,last);
        offset=end;
        if(a>=z)continue;
        if(result.runs.empty())result.rtl=(SBParagraphGetBaseLevel(paragraph.get())&1)!=0;
        std::unique_ptr<const _SBLine,decltype(&SBLineRelease)> visual(SBParagraphCreateLine(paragraph.get(),a,z-a),SBLineRelease);
        if(!visual)throw std::runtime_error("Unicode bidi line resolution failed");
        auto count=SBLineGetRunCount(visual.get());auto runs=SBLineGetRunsPtr(visual.get());
        if(count&&!runs)throw std::runtime_error("invalid Unicode bidi runs");
        for(SBUInteger i=0;i<count;++i){
            const auto& r=runs[i];
            if(r.offset<a||r.offset>z||r.length>z-r.offset)throw std::runtime_error("invalid Unicode bidi run");
            result.runs.push_back({p.base+r.offset,r.length,(r.level&1)!=0});
        }
    }
    return result;
}
BidiLine bidi_line(std::string_view text){return BidiParagraph(text).line(0,text.size());}

std::vector<std::size_t> grapheme_boundaries(std::string_view text) {
    if (text.empty()) return {0};
    std::vector<std::size_t> result{0};
    utf8proc_int32_t previous, state = 0;
    for (auto offset = decode(text, 0, previous); offset < text.size();) {
        utf8proc_int32_t code;
        const auto length = decode(text, offset, code);
        if (utf8proc_grapheme_break_stateful(previous, code, &state)) result.push_back(offset);
        previous = code;
        offset += length;
    }
    result.push_back(text.size());
    return result;
}

namespace {
std::string base_language(std::string_view language){
    std::string lang;
    for(unsigned char c:language){
        if(c=='-'||c=='_')break;
        if(c>='A'&&c<='Z')c+=32;
        if(c<'a'||c>'z')return {};
        lang+=char(c);
    }
    return lang;
}
bool alphabetic(utf8proc_int32_t c){
    auto cat=utf8proc_category(c);
    return cat>=UTF8PROC_CATEGORY_LU&&cat<=UTF8PROC_CATEGORY_LO;
}
std::string patterns(std::string_view language){
    auto lang=base_language(language);
    if(lang.empty())return {};
    std::filesystem::path path;
    bool plain=false;
    if(const char* root=std::getenv("QUOINSTONE_HYPHEN_PATTERNS")){
        path=std::filesystem::path(root)/(lang+".patterns");
        if(!std::filesystem::is_regular_file(path))return {};
    }else if(lang=="en"){
        path=postscript::bundled_texlib()/"hyphen.tex";plain=true;
    }else return {};
    std::ifstream in(path,std::ios::binary|std::ios::ate);
    if(!in)return {};
    auto size=in.tellg();
    if(size<0||size>4*1024*1024)throw std::runtime_error("hyphenation pattern file too large");
    std::string data(static_cast<size_t>(size),'\0');in.seekg(0);
    if(!in.read(data.data(),size))throw std::runtime_error("cannot read hyphenation patterns");
    // Strip TeX comments and extract only the bundled Plain patterns group.
    std::string clean;bool comment=false;
    for(char c:data){if(c=='\n'){comment=false;clean+=c;}else if(c=='%'&&plain)comment=true;else if(!comment)clean+=c;}
    if(!plain)return clean;
    auto a=clean.find("\\patterns{");
    if(a==std::string::npos)throw std::runtime_error("missing Plain hyphenation patterns");
    a+=10;auto z=clean.find('}',a);
    if(z==std::string::npos)throw std::runtime_error("unterminated Plain hyphenation patterns");
    return clean.substr(a,z-a);
}
void add_hyphenation(std::string_view text,std::string_view language,std::map<size_t,bool>& breaks){
    auto lang=base_language(language);auto data=patterns(language);
    if(data.empty())return;
    // Cache one exact pattern model per worker; a changed file content or
    // language always invalidates the model, with no global mutable object.
    struct Cached {std::string lang,data;std::unique_ptr<quotex::Hyphenator> model;};
    static thread_local Cached current;
    if(!current.model||current.lang!=lang||current.data!=data){
        auto model=std::make_unique<quotex::Hyphenator>();
        if(!model->load_patterns(lang,data))throw std::runtime_error("invalid hyphenation patterns for "+lang);
        current={lang,std::move(data),std::move(model)};
    }
    for(size_t a=0,z=0;z<=text.size();){
        utf8proc_int32_t cp=0;size_t len=z<text.size()?decode(text,z,cp):0;
        if(len&&alphabetic(cp)){z+=len;continue;}
        if(z>a){
            std::string word(text.substr(a,z-a));
            // ASCII case folding preserves byte offsets; non-ASCII is left
            // unchanged since mappings can change encoded length.
            for(char& c:word)if(c>='A'&&c<='Z')c=char(c+32);
            for(auto at:current.model->hyphenate(word,lang))
                if(at>0&&static_cast<size_t>(at)<word.size())breaks.try_emplace(a+static_cast<size_t>(at),true);
        }
        if(!len)break;
        z+=len;a=z;
    }
}
}
std::vector<BreakOpportunity> break_opportunities(std::string_view text,std::string_view language){
    const auto graphemes=grapheme_boundaries(text);
    std::map<size_t,bool> breaks{{0,false},{text.size(),false}};
    std::set<size_t> mandatory;
#ifdef QUOINSTONE_HAS_ICU
    if(text.size()>static_cast<size_t>(std::numeric_limits<int32_t>::max()))throw std::length_error("line break input too long");
    UErrorCode status=U_ZERO_ERROR;
    const std::string locale(language);
    std::unique_ptr<UBreakIterator,decltype(&ubrk_close)> iterator(ubrk_open(UBRK_LINE,locale.c_str(),nullptr,0,&status),ubrk_close);
    if(U_FAILURE(status)||!iterator)throw std::runtime_error("ICU line-boundary iterator failed");
    UText utf8=UTEXT_INITIALIZER;
    struct Close{UText* text;~Close(){utext_close(text);}} close{&utf8};
    utext_openUTF8(&utf8,text.data(),static_cast<int64_t>(text.size()),&status);
    ubrk_setUText(iterator.get(),&utf8,&status);
    if(U_FAILURE(status))throw std::runtime_error("ICU UTF-8 line boundaries failed");
    for(int32_t offset=ubrk_first(iterator.get());offset!=UBRK_DONE;offset=ubrk_next(iterator.get()))
        if(offset>0&&static_cast<size_t>(offset)<text.size()){
            auto at=static_cast<size_t>(offset);breaks.emplace(at,false);
            if(ubrk_getRuleStatus(iterator.get())>=UBRK_LINE_HARD)mandatory.insert(at);
        }
#else
    // Conservative fallback: common breakable whitespace, visible hyphens
    // and CJK ideographic adjacency only. No UAX #14 completeness claim.
    auto ideographic=[](int32_t c){return (c>=0x3400&&c<=0x9fff)||(c>=0x20000&&c<=0x323af);};
    for(size_t i=0;i<text.size();){
        utf8proc_int32_t cp,next=0;auto len=decode(text,i,cp);auto z=i+len;
        if(z<text.size())decode(text,z,next);
        if(cp=='\n'||cp==0x2028||cp==0x2029){breaks.try_emplace(z,false);mandatory.insert(z);}
        if(cp==' '||cp=='\t'||cp=='-'||cp==0x200b||cp==0x2010||
           (ideographic(cp)&&ideographic(next)))breaks.try_emplace(z,false);
        i=z;
    }
#endif
    // Explicit discretionary soft hyphens are not ordinary punctuation.
    for(size_t i=0;i<text.size();){utf8proc_int32_t cp;auto len=decode(text,i,cp);i+=len;
        if(cp==0xad&&i<text.size())breaks[i]=true;}
    add_hyphenation(text,language,breaks);
    std::vector<BreakOpportunity> result;
    for(auto [offset,hyphen]:breaks)
        if(std::binary_search(graphemes.begin(),graphemes.end(),offset))result.push_back({offset,hyphen&&!mandatory.contains(offset),mandatory.contains(offset)});
    return result;
}
std::vector<std::string> preferred_font_names(std::string_view language,hb_script_t script){
    const auto lang=base_language(language);
    if(script==HB_SCRIPT_HAN){
        if(lang=="ja")return {"CJKjp","SansJP"};
        if(lang=="ko")return {"CJKkr","SansKR"};
        if(lang=="zh"){
            std::string locale(language);
            for(char& c:locale){if(c>='A'&&c<='Z')c=char(c+32);if(c=='_')c='-';}
            if(locale.find("-hk")!=std::string::npos)return {"CJKhk","SansHK","CJKtc","SansTC","CJKsc","SansSC"};
            if(locale.find("-hant")!=std::string::npos||locale.find("-tw")!=std::string::npos)
                return {"CJKtc","SansTC","CJKhk","SansHK","CJKsc","SansSC"};
            return {"CJKsc","SansSC","CJKtc","SansTC"};
        }
    }
    if(script==HB_SCRIPT_ARABIC)return {"NotoSansArabic","NotoNaskhArabic"};
    if(script==HB_SCRIPT_HEBREW)return {"NotoSansHebrew"};
    if(script==HB_SCRIPT_DEVANAGARI)return {"NotoSansDevanagari"};
    return {};
}

}
