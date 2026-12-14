*Long Post Warning*

For now, I am writing the first of the 5 Lisp implementations -- Lisp#q1 or "SKITZO", and bit of Lisp#q3 or "Ruse". As for the book itself, I am writing the script for a bespoke document preparation system (a very small one) to write the book with (yes, it _will_ support macros!). I said the 'Dan Friedman to Nils Holm gamut' because Dan is one of the oldest Lisp authors (and I love all his books), and Nils is one of the youngest (love all his books too). I'm 32 so I would be the 'next generation' of Lisp authors, if I dare say. _I realize I'm being brash_. 

As for my credentials, I've studied SWE for 5 semesters. 3 semesters in 2018-2019 and 2 semesters this year. I have bipolarity so it's hard for me to stick to plans, even ones as big as college majors :( I have dropped out of 3 other majors too. Will I drop writing this book? The reason I made this thread is, I knew this is a nice sub, so maybe people would give me some encouragement.

I realize some people may not like these credentials for writing books, that's why the books are free. My cousin has a post-phd in mathematical logic so maybe he would proof-read it. I myself, even at my 'advanced age', will start a very unorthodox 4-year compsci program.

Anyways as soon as anything readable is ready, I will post "The Lisp Quintet" repository here.

My plans for the first 3 lisps:

Lisp#q1, SKITZO: The simplest, _most functional_ Lisp, in Python, uses old 80s methods like graph reduction and supercombinators. I have a lot of papers about supercombinators queued up to, hopefully, Satan-willingly, cite in this book. I am obsessed with supercombinators, and I _still_ fail to fully grasp them.

Lisp#q2, TeXPresso: A variant of Lisp that translates down to LaTeX3's expl3 (yes, I'm Chubak, some people will get it, most won't). In OCaml. I _hate the term 'transpiler'_ (especially as it pertains to Lisp!) but it will teach you to make Lisp 'transpilers'. 

Lisp#q3, Ruse: A fully-fledged R5RS Scheme written in C, with mark&sweep GC. I have some 'scribbling' for this one. [Here](https://github.com/Chubek/chubek/blob/master/ruse-wip-old.c) is attempt #222. It's full of errors but the point of this code (I have written and re-written Ruse 20000 time, I swear) is to 'burn it to the point of perfection'. Ruse will be translated to bytecode AFTER having reduced the expressions, via lambda lifting/hoisting and, and several other Scheme optimizations tricks (short of an [Appel-approved](https://github.com/Chubek/chubek/blob/master/Screenshot_20250610_073133.png) IR).

Now, as for Lisp#q4 and Lisp#q5, they're still brewing. Frankly, they are all brewing in my mind, and they are all subject to change. I still have to write Lisp#q1, let's not think about Lisp#q5! But, just for the sake of _speculation_:

Lisp#q4: Something based on [this](https://github.com/Chubek/chubek/blob/master/vm-non-restrict-fn.pdf) paper. I'm mostly talking about the JS/Web side of things, mind you. This is the paper where `asm.js` comes from, and if you saw the PDF file that ran DOOM, you'd know `asm.js` is powerful. Any ideas? 

Lisp#q5: This has got more ideation in my mind. Basically, use Lisp#q3 (Ruse) to write an Scheme that compiles down to an IR like ANF, optimizes, then compiles down to another IR (itself written in Ruse) that compiles down to several targets, like [QBE](https://github.com/Chubek), LLVM, x86-64 (it won't compile to any RISC assemblies, just x86-64), and WASM --- which ties it to Lisp#q4. Dunno.

If you wanna encourage, lambast, insult, or advise me, go ahead. Thanks.

This book might take some time to write btw, I realize.

And yes, I realize my dream may not come to fruition. In the millenia that I have been alive, I've learned that, speculting about what might come true is more fun than when things that will actually manifest!

And yes, I am not the best speaker of English, but I will have my friend who has a phd in English literature (he can read Ulysses without a guide!) edit it.

Ok sorry if this post is long. Bye.