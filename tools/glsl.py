"""A small translator for the GLSL subset of the user's LOVE shaders (balatro-src/resources/shaders/*.fs).

It reads a shader's text at build time and turns each function into Python, so the effects' formulas live only in the
user's files; our tools supply the inputs (uniforms, texture, coordinates) and pack the results for the PS1.

Covered: comments, #define (object-like, expanded as text), #if / #ifdef / #ifndef / #else / #endif, extern uniforms,
functions, float / int / bool / vec2-4 values, swizzles and [i], + - * / with scalar broadcast, ?:, && || !,
comparisons, if / else, for loops with constant bounds, return, and the builtins in FUNCS. Anything else raises
GLSLError naming the line, so a shader that moves past this subset fails the build loudly instead of drawing wrong.

Python floats are doubles (the GPU's are 32-bit); length() is math.hypot and mod() Python's exact %.

    sh = glsl.Shader("splash.fs")
    sh.U.update(time=20.0, ...)                  # uniforms; love_ScreenSize is one too
    f = sh.function("effect")                    # the value effect() returns
    g = sh.function("effect", returns="smoke_res")  # a local's value where effect() returns
    h = sh.function("effect", after="smoke_res")    # the rest of effect() after that local's last top-level write;
    h(smoke_res=0.5, ...)                        # the locals it needs are keyword arguments
"""
import builtins
import math
import re

TYPES = {"number": "float", "float": "float", "int": "int", "bool": "bool", "vec2": "vec2", "vec3": "vec3",
         "vec4": "vec4", "Image": "Image", "void": "void"}
QUALS = {"highp", "mediump", "lowp", "const", "in"}
SIZE = {"float": 1, "int": 1, "bool": 1, "vec2": 2, "vec3": 3, "vec4": 4}
SWZ = {c: i for s in ("xyzw", "rgba", "stpq") for i, c in enumerate(s)}
BUILTIN_UNIFORMS = {"love_ScreenSize": "vec4"}
TOKEN = re.compile(r"\s*(?:(?P<num>(?:\d+\.\d*|\.\d+)(?:[eE][-+]?\d+)?|\d+[eE][-+]?\d+|\d+)|(?P<id>[A-Za-z_]\w*)|"
                   r"(?P<op>\+=|-=|\*=|/=|==|!=|<=|>=|&&|\|\||\+\+|--|[-+*/<>=!?:;,.(){}\[\]]))")


class GLSLError(Exception):
    pass


def vec(n):
    return "float" if n == 1 else f"vec{n}"


def preprocess(text, defs):
    """-> [(line number, line)] with comments and inactive #if branches blanked; fills defs from #define."""
    text = re.sub(r"/\*.*?\*/", lambda m: "\n" * m[0].count("\n"), text, flags=re.S)
    text = re.sub(r"//[^\n]*", "", text)
    out, stack = [], []  # [active, a branch was taken]
    for ln, line in enumerate(text.split("\n"), 1):
        s, active = line.strip(), all(a for a, _ in stack)
        if not s.startswith("#"):
            out.append((ln, line if active else ""))
            continue
        d, rest = re.match(r"#\s*(\w+)\s*(.*)", s).groups()
        if d in ("if", "ifdef", "ifndef"):
            c = rest in defs if d == "ifdef" else rest not in defs if d == "ifndef" else condition(rest, defs, ln)
            stack.append([c, c])
        elif d == "else" and stack:
            stack[-1][0] = not stack[-1][1]
        elif d == "endif" and stack:
            stack.pop()
        elif d == "define":
            if active:
                name, body = re.match(r"(\w+)\s*(.*)", rest).groups()
                if body.startswith("("):
                    raise GLSLError(f"line {ln}: function-like #define")
                defs[name] = body.strip()
        else:
            raise GLSLError(f"line {ln}: unsupported #{d}")
        out.append((ln, ""))
    if stack:
        raise GLSLError("unclosed #if")
    return out


def condition(expr, defs, ln):
    e = re.sub(r"defined\s*\(\s*(\w+)\s*\)", lambda m: " 1 " if m[1] in defs else " 0 ", expr)
    e = e.replace("||", " or ").replace("&&", " and ")
    e = re.sub(r"!(?!=)", " not ", e)
    e = re.sub(r"[A-Za-z_]\w*", lambda m: m[0] if m[0] in ("or", "and", "not") else str(defs.get(m[0], 0)), e)
    try:
        return bool(eval(e, {"__builtins__": {}}))
    except Exception:
        raise GLSLError(f"line {ln}: can't evaluate #if {expr}")


def tokenize(lines, defs):
    """-> [(kind, text, line)], #define names expanded as text (as the GLSL preprocessor does)."""
    def scan(s, ln, depth=0):
        pos, toks = 0, []
        while pos < len(s):
            if s[pos:].strip() == "":
                break
            m = TOKEN.match(s, pos)
            if not m:
                raise GLSLError(f"line {ln}: unexpected {s[pos:].strip()[:20]!r}")
            pos = m.end()
            kind = m.lastgroup
            if kind == "id" and m[kind] in defs:
                if depth > 20:
                    raise GLSLError(f"line {ln}: recursive #define {m[kind]}")
                toks += scan(defs[m[kind]], ln, depth + 1)
            else:
                toks.append((kind, m[kind], ln))
        return toks
    return [t for ln, line in lines for t in scan(line, ln)] + [("end", "", 0)]


class Parser:
    def __init__(self, toks):
        self.t, self.i = toks, 0

    def peek(self, k=0):
        return self.t[self.i + k]

    def next(self):
        tok = self.t[self.i]
        self.i += 1
        return tok

    def error(self, msg):
        tok = self.peek()
        raise GLSLError(f"line {tok[2]}: {msg} at {tok[1]!r}")

    def accept(self, text):
        if self.peek()[1] == text and self.peek()[0] != "end":
            self.i += 1
            return True
        return False

    def expect(self, text):
        if not self.accept(text):
            self.error(f"expected {text!r}")

    def name(self):
        if self.peek()[0] != "id":
            self.error("expected a name")
        return self.next()[1]

    def type(self):
        while self.peek()[1] in QUALS:
            self.next()
        t = self.peek()[1]
        if t not in TYPES:
            self.error("unsupported type")
        self.next()
        return TYPES[t]

    def is_type(self):
        k = 0
        while self.peek(k)[1] in QUALS:
            k += 1
        return self.peek(k)[1] in TYPES

    def program(self):
        uniforms, funcs = dict(BUILTIN_UNIFORMS), {}
        while self.peek()[0] != "end":
            if self.accept("extern") or self.accept("uniform"):
                t = self.type()
                uniforms[self.name()] = t
                self.expect(";")
                continue
            t = self.type()
            name = self.name()
            if not self.accept("("):
                self.error("only uniforms and functions at the top level")
            params = []
            if not self.accept(")"):
                if self.peek()[1] == "void" and self.peek(1)[1] == ")":
                    self.next()
                else:
                    while True:
                        pt = self.type()
                        params.append((pt, self.name()))
                        if not self.accept(","):
                            break
                self.expect(")")
            funcs[name] = (t, params, self.block())
        return uniforms, funcs

    def block(self):
        self.expect("{")
        body = []
        while not self.accept("}"):
            body.append(self.statement())
        return ("block", body)

    def statement(self):
        tok = self.peek()
        if tok[1] == "{":
            return self.block()
        if self.accept(";"):
            return ("block", [])
        if self.accept("if"):
            self.expect("(")
            c = self.expr()
            self.expect(")")
            a = self.statement()
            return ("if", c, a, self.statement() if self.accept("else") else None, tok[2])
        if self.accept("for"):
            self.expect("(")
            t = self.type()
            var = self.name()
            self.expect("=")
            init = self.expr()
            self.expect(";")
            cond = self.expr()
            self.expect(";")
            if not ((self.accept(var) and self.accept("++")) or (self.accept("++") and self.accept(var))):
                self.error("only i++ loops")
            self.expect(")")
            return ("for", t, var, init, cond, self.statement(), tok[2])
        if self.accept("return"):
            e = None if self.peek()[1] == ";" else self.expr()
            self.expect(";")
            return ("ret", e, tok[2])
        if self.is_type():
            t = self.type()
            decls = []
            while True:
                n = self.name()
                decls.append(("decl", t, n, self.expr() if self.accept("=") else None, tok[2]))
                if not self.accept(","):
                    break
            self.expect(";")
            return decls[0] if len(decls) == 1 else ("block", decls, "flat")
        lhs = self.postfix()
        op = self.next()[1]
        if op not in ("=", "+=", "-=", "*=", "/="):
            self.i -= 1
            self.error("expected an assignment")
        e = self.expr()
        self.expect(";")
        return ("assign", lhs, op, e, tok[2])

    def expr(self):
        c = self.binary(0)
        if self.accept("?"):
            a = self.expr()
            self.expect(":")
            return ("tern", c, a, self.expr())
        return c

    LEVELS = [("||",), ("&&",), ("==", "!="), ("<", ">", "<=", ">="), ("+", "-"), ("*", "/")]

    def binary(self, level):
        if level == len(self.LEVELS):
            return self.unary()
        e = self.binary(level + 1)
        while self.peek()[0] == "op" and self.peek()[1] in self.LEVELS[level]:
            op = self.next()[1]
            e = ("bin", op, e, self.binary(level + 1))
        return e

    def unary(self):
        if self.peek()[0] == "op" and self.peek()[1] in ("-", "!", "+"):
            return ("un", self.next()[1], self.unary())
        return self.postfix()

    def postfix(self):
        e = self.primary()
        while True:
            if self.accept("."):
                e = ("swz", e, self.name())
            elif self.accept("["):
                e = ("idx", e, self.expr())
                self.expect("]")
            else:
                return e

    def primary(self):
        kind, text, ln = self.next()
        if kind == "num":
            return ("num", text)
        if kind == "id":
            if self.accept("("):
                args = []
                if not self.accept(")"):
                    while True:
                        args.append(self.expr())
                        if not self.accept(","):
                            break
                    self.expect(")")
                return ("call", text, args, ln)
            return ("var", text)
        if text == "(":
            e = self.expr()
            self.expect(")")
            return e
        self.i -= 1
        self.error("unexpected token")


SIMPLE = re.compile(r"^[\w.]+(\[\d+\])?$")
ELEMENTWISE = {"sin": "_m.sin({})", "cos": "_m.cos({})", "tan": "_m.tan({})", "abs": "abs({})", "floor": "_m.floor({})",
               "sqrt": "_m.sqrt({})", "exp": "_m.exp({})", "fract": "({0} - _m.floor({0}))"}
FUNCS = set(ELEMENTWISE) | {"min", "max", "mod", "pow", "clamp", "atan", "length", "dot", "float", "vec2", "vec3",
                            "vec4", "Texel"}


class Gen:
    """Python source for one function. Values are scalarised: a vec3 local v is v_v_0, v_v_1, v_v_2."""

    def __init__(self, shader, name, returns=None, after=None):
        self.sh, self.name = shader, name
        self.py = f"f_{name}" + (f"__{returns or ''}__{after or ''}" if returns or after else "")
        rt, params, body = shader.funcs[name]
        self.rtype, self.returns = rt, returns
        self.env = dict(params and [(n, t) for t, n in params])
        self.used_uniforms, self.lines, self.pre, self.tmp = set(), [], [], 0
        stmts = body[1]
        keyword, used = [], set()
        if after:
            last = max((i for i, s in enumerate(stmts) if writes(s, after)), default=None)
            if last is None:
                raise GLSLError(f"{name}: no top-level statement writes {after}")
            skipped, stmts = stmts[:last + 1], stmts[last + 1:]
            decls = {}
            for s in skipped:
                collect_decls(s, decls)
            for s in stmts:
                collect_names(s, used)
            keyword = [(t, n) for n, t in decls.items() if n in used]
            self.env.update(decls)
        if returns:
            last = max((i for i, s in enumerate(stmts) if writes(s, returns)), default=None)
            if last is None:
                raise GLSLError(f"{name}: no local {returns}")
            # nothing after its last write can change it: stop there (an earlier return still returns it)
            stmts = stmts[:last + 1] + [("ret", None, 0)]
        for s in stmts:
            collect_names(s, used)
        for s in stmts:
            self.stmt(s, 1)
        for t, n in params + keyword:
            if n in dir(builtins) or n in ("U", "_m"):
                raise GLSLError(f"{name}: a parameter named {n}")
        args = [n for t, n in params] if not after else [f"{n}=None" for t, n in params + keyword]
        head = [f"def {self.py}({', '.join(args)}):"]
        for t, n in params + keyword:
            if n in used:  # inputs the code doesn't read may be left out
                head.append(f"    {self.unpack(t, n)} = {n}")
        for u in sorted(self.used_uniforms):
            head.append(f"    {self.unpack(shader.uniforms[u], u)} = U[{u!r}]")
        self.src = "\n".join(head + (self.lines or ["    pass"]))

    def unpack(self, t, n):
        return f"v_{n}" if SIZE.get(t, 1) == 1 else ", ".join(self.comp_names(n, t)) + ","

    def comp_names(self, n, t):
        return [f"v_{n}"] if SIZE.get(t, 1) == 1 else [f"v_{n}_{i}" for i in range(SIZE[t])]

    def atom(self, s):
        if SIMPLE.match(s) or re.fullmatch(r"\(?-?[\d.e+-]+\)?", s):
            return s
        self.tmp += 1
        self.pre.append(f"_t{self.tmp} = {s}")
        return f"_t{self.tmp}"

    def emit(self, line, depth):
        self.lines += ["    " * depth + p for p in self.pre] + ["    " * depth + line]
        self.pre = []

    def var(self, n):
        if n in self.env:
            return self.env[n]
        if n in self.sh.uniforms:
            self.used_uniforms.add(n)
            return self.sh.uniforms[n]
        raise GLSLError(f"{self.name}: unknown name {n}")

    def expr(self, e):
        """-> (type, [component sources])"""
        k = e[0]
        if k == "num":
            is_float = any(c in e[1] for c in ".eE")
            return ("float", [repr(float(e[1]))]) if is_float else ("int", [str(int(e[1]))])
        if k == "var":
            t = self.var(e[1])
            if t == "Image":
                return t, [f"v_{e[1]}"]
            return t, self.comp_names(e[1], t)
        if k == "swz":
            t, c = self.expr(e[1])
            if t not in ("vec2", "vec3", "vec4") or len(e[2]) > 4 or any(ch not in SWZ or SWZ[ch] >= len(c) for ch in e[2]):
                raise GLSLError(f"{self.name}: bad swizzle .{e[2]} of {t}")
            return vec(len(e[2])), [c[SWZ[ch]] for ch in e[2]]
        if k == "idx":
            t, c = self.expr(e[1])
            if e[2][0] != "num" or t not in ("vec2", "vec3", "vec4") or int(e[2][1]) >= len(c):
                raise GLSLError(f"{self.name}: only constant indexes into vectors")
            return "float", [c[int(e[2][1])]]
        if k == "un":
            t, c = self.expr(e[2])
            if e[1] == "!":
                return "bool", [f"(not {c[0]})"]
            return t, [f"(-{x})" if e[1] == "-" else x for x in c]
        if k == "bin":
            return self.binary(*e[1:])
        if k == "tern":
            _, (c,) = self.expr(e[1])
            ta, a = self.expr(e[2])
            tb, b = self.expr(e[3])
            if len(a) != len(b):
                raise GLSLError(f"{self.name}: ?: with {ta} and {tb}")
            c = self.atom(c) if len(a) > 1 else c
            return ta, [f"({x} if {c} else {y})" for x, y in zip(a, b)]
        if k == "call":
            return self.call(e[1], e[2], e[3])
        raise GLSLError(f"{self.name}: unsupported expression {k}")

    def broadcast(self, a, b, what):
        if len(a) == len(b):
            return a, b
        if len(a) == 1:
            return [self.atom(a[0])] * len(b), b
        if len(b) == 1:
            return a, [self.atom(b[0])] * len(a)
        raise GLSLError(f"{self.name}: {what} of vectors of different sizes")

    def binary(self, op, l, r):
        tl, a = self.expr(l)
        tr, b = self.expr(r)
        if op in ("&&", "||"):
            return "bool", [f"({a[0]} {'and' if op == '&&' else 'or'} {b[0]})"]
        if op in ("<", ">", "<=", ">=", "==", "!="):
            if len(a) > 1 or len(b) > 1:
                raise GLSLError(f"{self.name}: comparison of vectors")
            return "bool", [f"({a[0]} {op} {b[0]})"]
        if op == "/" and tl == tr == "int":
            raise GLSLError(f"{self.name}: integer division")
        a, b = self.broadcast(a, b, op)
        t = vec(len(a)) if len(a) > 1 else ("int" if tl == tr == "int" else "float")
        return t, [f"({x} {op} {y})" for x, y in zip(a, b)]

    def call(self, f, args, ln):
        vals = [self.expr(a) for a in args]
        if f in self.sh.funcs:
            rt, params, _ = self.sh.funcs[f]
            if len(params) != len(vals) or any(SIZE.get(pt, 1) != len(c) for (pt, _), (_, c) in zip(params, vals)):
                raise GLSLError(f"line {ln}: arguments of {f}")
            self.sh.need(f)
            src = f"f_{f}({', '.join(c[0] if len(c) == 1 else '(' + ', '.join(c) + ')' for _, c in vals)})"
            if SIZE.get(rt, 1) == 1:
                return rt, [self.atom(src)]
            t = self.atom(src)
            return rt, [f"{t}[{i}]" for i in range(SIZE[rt])]
        if f not in FUNCS:
            raise GLSLError(f"line {ln}: unsupported function {f}")
        if f in ("vec2", "vec3", "vec4"):
            n = SIZE[f]
            flat = [x for _, c in vals for x in c]
            if len(flat) == 1:
                return f, [self.atom(flat[0])] * n
            if len(flat) != n:
                raise GLSLError(f"line {ln}: {f} from {len(flat)} values")
            return f, flat
        if f == "float":
            return "float", [f"float({vals[0][1][0]})"]
        if f == "Texel":
            t = self.atom(f"{vals[0][1][0]}(({', '.join(vals[1][1])}))")
            return "vec4", [f"{t}[{i}]" for i in range(4)]
        if f in ELEMENTWISE:
            t, c = vals[0]
            return t, [ELEMENTWISE[f].format(x) for x in c]
        if f == "length":
            c = vals[0][1]
            return "float", [f"abs({c[0]})" if len(c) == 1 else f"_m.hypot({', '.join(c)})"]
        if f == "dot":
            a, b = vals[0][1], vals[1][1]
            if len(a) != len(b):
                raise GLSLError(f"line {ln}: dot of different sizes")
            return "float", ["(" + " + ".join(f"{x} * {y}" for x, y in zip(a, b)) + ")"]
        if f == "atan":
            if len(vals) == 2:
                return "float", [f"_m.atan2({vals[0][1][0]}, {vals[1][1][0]})"]
            return "float", [f"_m.atan({vals[0][1][0]})"]
        if f == "clamp":
            (t, x), (_, lo), (_, hi) = vals
            x, lo = self.broadcast(x, lo, f)
            x, hi = self.broadcast(x, hi, f)
            return t, [f"min(max({a}, {b}), {c})" for a, b, c in zip(x, lo, hi)]
        (ta, a), (tb, b) = vals
        a, b = self.broadcast(a, b, f)
        t = vec(len(a)) if len(a) > 1 else "float"
        form = {"min": "min({}, {})", "max": "max({}, {})", "mod": "({} % {})", "pow": "({} ** {})"}[f]
        return t, [form.format(x, y) for x, y in zip(a, b)]

    def target(self, e):
        """An assignment's left side -> component names."""
        if e[0] == "var":
            t = self.var(e[1])
            if e[1] not in self.env:
                raise GLSLError(f"{self.name}: assignment to uniform {e[1]}")
            return self.comp_names(e[1], t)
        if e[0] in ("swz", "idx"):
            return self.expr(e)[1]
        raise GLSLError(f"{self.name}: can't assign to {e[0]}")

    def stmt(self, s, d):
        k = s[0]
        if k == "block":
            for x in s[1]:
                self.stmt(x, d)
        elif k == "decl":
            _, t, n, e, ln = s
            if t not in SIZE:
                raise GLSLError(f"line {ln}: local of type {t}")
            self.env[n] = t
            names = self.comp_names(n, t)
            c = self.expr(e)[1] if e else ["0.0"] * len(names)
            if len(c) != len(names):
                raise GLSLError(f"line {ln}: {t} {n} from {len(c)} values")
            self.emit(f"{', '.join(names)} = {', '.join(c)}", d)
        elif k == "assign":
            _, lhs, op, e, ln = s
            names = self.target(lhs)
            c = self.expr(e)[1]
            if len(c) == 1 and len(names) > 1 and op != "=":
                c = [self.atom(c[0])] * len(names)
            if len(c) != len(names):
                raise GLSLError(f"line {ln}: {len(names)} components from {len(c)}")
            rhs = c if op == "=" else [f"({n} {op[0]} {x})" for n, x in zip(names, c)]
            self.emit(f"{', '.join(names)} = {', '.join(rhs)}", d)
        elif k == "if":
            _, c, a, b, ln = s
            self.emit(f"if {self.expr(c)[1][0]}:", d)
            self.body(a, d + 1)
            if b:
                self.emit("else:", d)
                self.body(b, d + 1)
        elif k == "for":
            _, t, var, init, cond, body, ln = s
            if t != "int" or init[0] != "num" or cond[0] != "bin" or cond[1] != "<" or cond[2] != ("var", var) or cond[3][0] != "num":
                raise GLSLError(f"line {ln}: only for (int i = A; i < B; i++) with constant A and B")
            self.env[var] = "int"
            self.emit(f"for v_{var} in range({int(init[1])}, {int(cond[3][1])}):", d)
            self.body(body, d + 1)
        elif k == "ret":
            _, e, ln = s
            if self.returns:
                t = self.env.get(self.returns)
                c = self.comp_names(self.returns, t)
            elif e is None:
                c = []
            else:
                c = self.expr(e)[1]
            self.emit("return" + (" " + c[0] if len(c) == 1 else f" ({', '.join(c)})" if c else ""), d)
        else:
            raise GLSLError(f"unsupported statement {k}")

    def body(self, s, d):
        n = len(self.lines)
        self.stmt(s, d)
        if len(self.lines) == n:
            self.emit("pass", d)


def writes(s, name):
    k = s[0]
    if k == "block":
        return any(writes(x, name) for x in s[1])
    if k == "decl":
        return s[2] == name
    if k == "assign":
        e = s[1]
        while e[0] in ("swz", "idx"):
            e = e[1]
        return e == ("var", name)
    if k == "if":
        return writes(s[2], name) or (s[3] is not None and writes(s[3], name))
    if k == "for":
        return writes(s[5], name)
    return False


def collect_decls(s, out):
    k = s[0]
    if k == "block":
        for x in s[1]:
            collect_decls(x, out)
    elif k == "decl":
        out[s[2]] = s[1]
    elif k == "if":
        collect_decls(s[2], out)
        if s[3] is not None:
            collect_decls(s[3], out)
    elif k == "for":
        collect_decls(s[5], out)
    return out


def collect_names(node, out):
    if isinstance(node, tuple):
        if node[:1] == ("var",):
            out.add(node[1])
        for x in node[1:]:
            collect_names(x, out)
    elif isinstance(node, list):
        for x in node:
            collect_names(x, out)
    return out


class Shader:
    def __init__(self, path=None, text=None):
        self.path = path
        if text is None:
            with open(path) as f:
                text = f.read()
        self.defs = {}
        try:
            self.uniforms, self.funcs = Parser(tokenize(preprocess(text, self.defs), self.defs)).program()
        except GLSLError as e:
            raise GLSLError(f"{path}: {e}") from None
        self.U = {"shadow": False}
        self.ns = {"_m": math, "U": self.U}
        self.done = set()

    def need(self, name):
        """Compiles a helper function (once) into the shared namespace."""
        if name not in self.done:
            self.done.add(name)
            self.compile(Gen(self, name))

    def compile(self, gen):
        exec(gen.src, self.ns)
        return self.ns[gen.py]

    def function(self, name="effect", returns=None, after=None):
        if name not in self.funcs:
            raise GLSLError(f"{self.path}: no function {name}")
        try:
            g = Gen(self, name, returns, after)
        except GLSLError as e:
            raise GLSLError(f"{self.path}: {e}") from None
        return self.compile(g)


def self_test():
    """A small shader that uses each piece once, against values worked out by hand."""
    sh = Shader(text="""
        #if defined(NOPE) || 1
        #define K 2.
        #else
        #define K 3.
        #endif
        extern highp vec2 wave;
        extern bool shadow;
        number half(number x) { return x / K; }   // a helper
        vec4 effect(vec4 colour, Image texture, vec2 tc, vec2 sc) {
            vec4 tex = Texel(texture, tc);
            vec2 uv = tc * 2. - 1.;
            number s = 0.;
            for (int i = 0; i < 3; i++) { s += float(i); }
            number l = length(uv) + dot(uv, vec2(1., 0.)) + mod(-1., K);
            if (uv.x > 0. && !shadow) { tex.rg = tex.gr; } else tex[2] = half(s) + wave.y;
            tex.a = max(min(l, 10.), 0.) * (uv.y < 0. ? -1. : 1.);
            return tex * colour + vec4(abs(-0.5), floor(1.5), 0., atan(0., 1.));
        }""")
    sh.U["wave"] = (0.0, 0.25)
    f = sh.function()
    tex = lambda c: (0.25, 0.75, 0.5, 1.0)
    assert f((1, 1, 1, 1), tex, (1.0, 0.5), (0, 0)) == (1.25, 1.25, 0.5, 3.0), f((1, 1, 1, 1), tex, (1.0, 0.5), (0, 0))
    assert f((1, 1, 1, 1), tex, (0.0, 0.0), (0, 0)) == (0.75, 1.75, 1.75, -(math.sqrt(2) - 1 + 1)), "else branch"
    assert sh.function(returns="s")((1, 1, 1, 1), tex, (0.0, 0.0), (0, 0)) == 3.0
    assert sh.function(after="s")(colour=(1, 1, 1, 1), tex=(0, 0, 0, 0), tc=(0.0, 0.0), uv=(-1.0, -1.0), s=4.0) == (0.5, 1.0, 2.25, -(math.sqrt(2) - 1 + 1))
    for bad in ("vec4 effect() { mat4 m; }", "vec4 effect() { return vec4(1., 2.); }", "#pragma x\nvec4 effect() {}",
                "vec4 effect() { float x = 1.; while (x < 2.) x += 1.; }", "vec4 effect() { return texture2D(t, uv); }"):
        try:
            Shader(text=bad).function()
        except GLSLError:
            continue
        raise AssertionError(f"accepted {bad!r}")
    print("glsl: self-test ok")


if __name__ == "__main__":
    self_test()
