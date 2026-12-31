# Eider's tenets

These decide what goes into Eider and what stays out. When two of them pull in different directions, the earlier one wins.

1. **Safe by default.** Safe code can't corrupt memory or have a data race, and a mistake stops the program instead of passing
   silently. No feature and no speedup is worth a hole in that.
2. **Small language, large reach.** The language has few features, and each works everywhere. We add one only if it makes many kinds
   of programs safer, faster or clearly simpler, and nothing that exists can do the job.
3. **Nothing for one app or library.** The language and the standard library know nothing about a particular framework, database,
   company or product. A need of one program is a reason to look for the general feature behind it, not to add a special case.
4. **Extend it from outside.** Libraries get the same tools we have: traits, generics, compile-time code, and calls to and from C.
   If a library can't be written well without changing the language, we fix what is missing for all libraries.
5. **Fit for any kind of program.** Systems software, services, command-line tools, web and desktop apps: the core has what they
   share, such as memory, concurrency, files, network and processes. What only some of them need is a library.
6. **You can see what code does.** Side effects are in a function's signature, errors are values, and there are no hidden
   conversions or macros. You can read a function without knowing the rest of the program.
7. **Fast without tricks.** Clear code should compile to fast code, and builds should take seconds. You pay only for what you use.
8. **One way to do it.** One formatter, one test tool, one kind of system error. When we find a better way, we replace the old one
   and say what to write instead.
9. **Easy for people and for agents.** An error says what is wrong and how to fix it. `eider build` and `eider test` are enough to
   work on a project.

## Where something belongs

Take the first answer that fits, from the top:

| Question | Then it goes into |
|---|---|
| Can it be a library? | a library, in a repository of its own |
| Is it about finding, fixing or showing code? | the tools |
| Does nearly every kind of program need it, or can only the runtime do it safely? | the standard library |
| Is it impossible, unsafe or much clumsier without the compiler, for many kinds of programs? | the language |

A proposal for the language also says what it would make unnecessary, and what today's best way to do it looks like.
