#include <quoinstone/latex.hpp>
#include <iostream>
#include <stdexcept>
#include <string_view>

namespace d = quoinstone::document;

static void check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

static std::string compile(quoinstone::tex::Engine& engine, std::string_view input,
                           d::Format format = d::Format::html) {
    d::Options options;
    options.format = format;
    auto result = engine.compile(input, options);
    if (!result) throw std::runtime_error(result.error);
    return result.bytes;
}

static void rejects(quoinstone::tex::Engine& engine, std::string_view input) {
    d::Options options;
    options.format = d::Format::html;
    check(!engine.compile(input, options), "unsupported input was accepted");
}

int main() {
    try {
        auto engine = quoinstone::latex::make_engine();
        auto plain = quoinstone::tex::make_engine();
        rejects(plain, R"(\begin{quotation}text\end{quotation})");
        rejects(plain, R"(\newline)");
        auto html = compile(engine, R"(\begin{quotation}quoted\end{quotation}one\newline two)");
        check(html.find("<blockquote>") != html.npos &&
              html.find("quoted") != html.npos, "quotation");
        check(html.find("<br") != html.npos, "newline");

        rejects(plain, R"(\begin{math}x\end{math})");
        html = compile(engine, R"(Inline \begin{math}x^2\end{math} and
            \begin{displaymath}\frac{a}{b}\end{displaymath})");
        check(html.find("<msup>") != html.npos &&
              html.find("display=\"block\"") != html.npos &&
              html.find("<mfrac>") != html.npos, "math environments");
        rejects(engine, R"(\begin{math}x\end{displaymath})");

        auto document = engine.parse(R"(\documentclass[12pt,a4paper]{book}
            \title{Example}\author{Writer}\begin{document}
            \maketitle\section{First}\label{first}
            \begin{enumerate}\item One\item Two\end{enumerate}
            See \ref{first}.\end{document})");
        check(document.class_name == "book" && document.a4 &&
              document.font_size == 12 && document.title == "Example" &&
              document.author == "Writer", "class and metadata");
        html = compile(engine, R"(\documentclass[12pt,a4paper]{book}
            \section{First}\label{first}
            \begin{enumerate}\item One\item Two\end{enumerate}
            See \ref{first}.)");
        check(html.find("<ol>") != html.npos && html.find("<li>") != html.npos &&
              html.find("href=\"#first\"") != html.npos, "list and reference");
        rejects(engine, R"(\documentclass[twocolumn]{book}x)");
        rejects(engine, R"(\documentclass{unknown}x)");

        rejects(engine, R"($\binom{n}{k}$)");
        auto math = compile(engine, R"(\usepackage{amsmath}$\binom{n}{k}$)", d::Format::mathml);
        check(math.find("<mfrac") != math.npos && math.find("linethickness=\"0\"") != math.npos,
              "binomial stack");
        check(math.find("(") != math.npos && math.find(")") != math.npos,
              "binomial delimiters");
        rejects(engine, R"($\binom{n}{k}$)");
        rejects(engine, R"(\usepackage{amsmath}$\binom{n}$)");
        rejects(engine, R"($\dfrac{a}{b}$)");
        math = compile(engine, R"(\usepackage{amsmath}$\dfrac{a}{b}+\tfrac{c}{d}$)",
                       d::Format::mathml);
        auto first_fraction = math.find("<mfrac>");
        check(first_fraction != math.npos &&
              math.find("<mfrac>", first_fraction + 1) != math.npos,
              "amsmath fraction aliases");
        rejects(engine, R"(\usepackage{amsmath}$\dfrac{a}$)");
        rejects(engine, R"($\tfrac{a}{b}$)");

        rejects(engine, R"($\varnothing$)");
        math = compile(engine, R"(\usepackage{amsmath,amssymb}$\binom{n}{\varnothing}$)",
                       d::Format::mathml);
        check(math.find("∅") != math.npos, "amssymb symbol");
        rejects(engine, R"($\varnothing$)");
        math=compile(engine,R"(\usepackage{amssymb}$\mathbb{R}$)",d::Format::mathml);
        check(math.find("mathvariant=\"double-struck\"")!=math.npos,"double-struck alphabet");
        rejects(engine, R"(\usepackage[anything]{amsmath}$x$)");
        rejects(engine, R"(\usepackage{hyperref}\autoref{missing})");
        std::cout << "latex format tests passed\n";
    } catch (const std::exception& e) {
        std::cerr << e.what() << '\n';
        return 1;
    }
}
