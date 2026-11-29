#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "cml_rt.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <direct.h>
#include <sys/stat.h>
#ifdef _MSC_VER
#include <BaseTsd.h>
typedef SSIZE_T ssize_t;
#pragma comment(lib, "ws2_32.lib")
#endif
#else
#include <arpa/inet.h>
#include <dirent.h>
#include <netdb.h>
#include <netinet/in.h>
#include <signal.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#endif

#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef enum {
    TAG_UNIT = 0,
    TAG_INT,
    TAG_FLOAT,
    TAG_BOOL,
    TAG_STR,
    TAG_TUPLE,
    TAG_NIL,
    TAG_CONS,
    TAG_ADT,
    TAG_STRUCT,
    TAG_HEAP_PTR,
    TAG_CLOSURE,
    TAG_VEC,
    TAG_DICT,
    TAG_SET,
    TAG_CPTR
} CmlTag;

typedef struct CmlObj {
    CmlTag tag;
    int64_t rc;
    union {
        int64_t i;
        double f;
        struct {
            char* data;
            int64_t len;
        } str;
        struct {
            int64_t len;
            CmlVal* items;
        } tuple;
        struct {
            CmlVal head;
            CmlVal tail;
            int64_t len;
        } cons;
        struct {
            int64_t tag_id;
            char* name;
            int64_t arity;
            CmlVal* fields;
        } adt;
        struct {
            char* name;
            int64_t nfields;
            char** fnames;
            CmlVal* fvals;
        } st;
        struct {
            int64_t alive;
            int64_t is_stack;
            CmlVal val;
            CmlVal* slot;
        } ptr;
        struct {
            CmlFnPtr fn;
            int64_t arity;
            int64_t nenv;
            CmlVal* env;
            int64_t nbound;
            CmlVal* bound;
        } clo;
        struct {
            int64_t len;
            int64_t cap;
            CmlVal* items;
        } vec;
        struct {
            int64_t len;
            int64_t cap;
            CmlVal* keys;
            CmlVal* vals;
        } dict;
        struct {
            int64_t len;
            int64_t cap;
            CmlVal* items;
        } set;
        struct {
            void* raw;
        } cptr;
    } u;
} CmlObj;

static struct CmlObj G_UNIT = {TAG_UNIT, 1, {0}};
static struct CmlObj G_TRUE = {TAG_BOOL, 1, {.i = 1}};
static struct CmlObj G_FALSE = {TAG_BOOL, 1, {.i = 0}};
static struct CmlObj G_NIL = {TAG_NIL, 1, {0}};

static int64_t g_heap_live = 0;
static int64_t g_rc_live = 0;
static int g_argc = 0;
static char** g_argv = NULL;

static void rt_panic(const char* msg) {
    fprintf(stderr, "runtime error: %s\n", msg);
    exit(1);
}

static CmlObj* alloc_obj(CmlTag tag) {
    CmlObj* o = (CmlObj*)calloc(1, sizeof(CmlObj));
    if (!o) rt_panic("out of memory");
    o->tag = tag;
    o->rc = 1;
    ++g_rc_live;
    return o;
}

static char* xstrdup(const char* s) {
    size_t n = strlen(s);
    char* p = (char*)malloc(n + 1);
    if (!p) rt_panic("out of memory");
    memcpy(p, s, n + 1);
    return p;
}

void cml_rt_init(int argc, char** argv) {
    g_argc = argc;
    g_argv = argv;
}

CmlVal cml_unit(void) { return &G_UNIT; }
CmlVal cml_bool(int64_t b) { return b ? &G_TRUE : &G_FALSE; }
CmlVal cml_nil(void) { return &G_NIL; }

CmlVal cml_int(int64_t v) {
    CmlObj* o = alloc_obj(TAG_INT);
    o->u.i = v;
    return o;
}

CmlVal cml_float(double v) {
    CmlObj* o = alloc_obj(TAG_FLOAT);
    o->u.f = v;
    return o;
}

CmlVal cml_str(const char* s, int64_t len) {
    CmlObj* o = alloc_obj(TAG_STR);
    char* buf = (char*)malloc((size_t)len + 1);
    if (!buf) rt_panic("out of memory");
    if (len > 0 && s) memcpy(buf, s, (size_t)len);
    buf[len] = '\0';
    o->u.str.data = buf;
    o->u.str.len = len;
    return o;
}

CmlVal cml_cstr(const char* s) {
    return cml_str(s ? s : "", s ? (int64_t)strlen(s) : 0);
}

CmlVal cml_cons(CmlVal hd, CmlVal tl) {
    CmlObj* o = alloc_obj(TAG_CONS);
    o->u.cons.head = hd;
    o->u.cons.tail = tl;
    int64_t tlen = (tl->tag == TAG_NIL) ? 0 : (tl->tag == TAG_CONS ? tl->u.cons.len : 0);
    o->u.cons.len = 1 + tlen;
    return o;
}

CmlVal cml_tuple_make(int64_t n, CmlVal* items) {
    CmlObj* o = alloc_obj(TAG_TUPLE);
    o->u.tuple.len = n;
    o->u.tuple.items = (CmlVal*)malloc(sizeof(CmlVal) * (size_t)(n > 0 ? n : 1));
    for (int64_t i = 0; i < n; ++i) o->u.tuple.items[i] = items[i];
    return o;
}

CmlVal cml_list_make(int64_t n, CmlVal* items) {
    CmlVal acc = cml_nil();
    for (int64_t i = n - 1; i >= 0; --i) {
        acc = cml_cons(items[i], acc);
    }
    return acc;
}

CmlVal cml_adt_make(int64_t tag, const char* name, int64_t n, CmlVal* fields) {
    CmlObj* o = alloc_obj(TAG_ADT);
    o->u.adt.tag_id = tag;
    o->u.adt.name = xstrdup(name);
    o->u.adt.arity = n;
    if (n > 0) {
        o->u.adt.fields = (CmlVal*)malloc(sizeof(CmlVal) * (size_t)n);
        for (int64_t i = 0; i < n; ++i) o->u.adt.fields[i] = fields[i];
    }
    return o;
}

CmlVal cml_struct_make(const char* name, int64_t n, const char** fnames, CmlVal* fvals) {
    CmlObj* o = alloc_obj(TAG_STRUCT);
    o->u.st.name = xstrdup(name);
    o->u.st.nfields = n;
    o->u.st.fnames = (char**)malloc(sizeof(char*) * (size_t)(n > 0 ? n : 1));
    o->u.st.fvals = (CmlVal*)malloc(sizeof(CmlVal) * (size_t)(n > 0 ? n : 1));
    for (int64_t i = 0; i < n; ++i) {
        o->u.st.fnames[i] = xstrdup(fnames[i]);
        o->u.st.fvals[i] = fvals[i];
    }
    return o;
}

CmlVal cml_closure(CmlFnPtr fn, int64_t arity, int64_t nenv, CmlVal* env) {
    CmlObj* o = alloc_obj(TAG_CLOSURE);
    o->u.clo.fn = fn;
    o->u.clo.arity = arity;
    o->u.clo.nenv = nenv;
    if (nenv > 0 && env) {
        o->u.clo.env = (CmlVal*)malloc(sizeof(CmlVal) * (size_t)nenv);
        for (int64_t i = 0; i < nenv; ++i) o->u.clo.env[i] = env[i];
    }
    o->u.clo.nbound = 0;
    o->u.clo.bound = NULL;
    return o;
}

void cml_closure_set_env(CmlVal clo, int64_t idx, CmlVal val) {
    if (clo && clo->tag == TAG_CLOSURE && idx >= 0 && idx < clo->u.clo.nenv) {
        clo->u.clo.env[idx] = val;
    }
}

CmlVal cml_apply1(CmlVal fn, CmlVal arg) {
    if (!fn || fn->tag != TAG_CLOSURE) rt_panic("attempt to call non-function value");
    int64_t ar = fn->u.clo.arity;
    int64_t nb = fn->u.clo.nbound;
    if (ar <= 1) {
        CmlVal a[1] = {arg};
        return fn->u.clo.fn(fn->u.clo.env, a);
    }
    if (nb + 1 < ar) {
        CmlObj* o = alloc_obj(TAG_CLOSURE);
        o->u.clo.fn = fn->u.clo.fn;
        o->u.clo.arity = ar;
        o->u.clo.nenv = fn->u.clo.nenv;
        o->u.clo.env = fn->u.clo.env;
        o->u.clo.nbound = nb + 1;
        o->u.clo.bound = (CmlVal*)malloc(sizeof(CmlVal) * (size_t)(nb + 1));
        for (int64_t i = 0; i < nb; ++i) o->u.clo.bound[i] = fn->u.clo.bound[i];
        o->u.clo.bound[nb] = arg;
        return o;
    }
    CmlVal* args = (CmlVal*)malloc(sizeof(CmlVal) * (size_t)ar);
    for (int64_t i = 0; i < nb; ++i) args[i] = fn->u.clo.bound[i];
    args[nb] = arg;
    CmlVal res = fn->u.clo.fn(fn->u.clo.env, args);
    free(args);
    return res;
}

CmlVal cml_apply_n(CmlVal fn, int64_t n, CmlVal* args) {
    CmlVal cur = fn;
    for (int64_t i = 0; i < n; ++i) {
        cur = cml_apply1(cur, args[i]);
    }
    return cur;
}

int64_t cml_is_true(CmlVal v) {
    if (!v || v->tag != TAG_BOOL) rt_panic("expected Bool");
    return v->u.i ? 1 : 0;
}

/* Formatting & String Conversion */
typedef struct {
    char* buf;
    size_t len;
    size_t cap;
} StrBuf;

static void sb_append(StrBuf* sb, const char* s, size_t n) {
    if (sb->len + n + 1 > sb->cap) {
        size_t nc = sb->cap ? sb->cap * 2 : 64;
        while (nc < sb->len + n + 1) nc *= 2;
        sb->buf = (char*)realloc(sb->buf, nc);
        sb->cap = nc;
    }
    if (n > 0) memcpy(sb->buf + sb->len, s, n);
    sb->len += n;
    sb->buf[sb->len] = '\0';
}

static void sb_cstr(StrBuf* sb, const char* s) { sb_append(sb, s, strlen(s)); }

static void format_val_rec(StrBuf* sb, CmlVal v, int quote_str) {
    if (!v) { sb_cstr(sb, "()"); return; }
    char tmp[128];
    switch (v->tag) {
        case TAG_UNIT: sb_cstr(sb, "()"); break;
        case TAG_INT:
            snprintf(tmp, sizeof(tmp), "%lld", (long long)v->u.i);
            sb_cstr(sb, tmp);
            break;
        case TAG_FLOAT:
            snprintf(tmp, sizeof(tmp), "%.15g", v->u.f);
            sb_cstr(sb, tmp);
            break;
        case TAG_BOOL:
            sb_cstr(sb, v->u.i ? "true" : "false");
            break;
        case TAG_STR:
            if (!quote_str) {
                sb_append(sb, v->u.str.data, (size_t)v->u.str.len);
            } else {
                sb_cstr(sb, "\"");
                for (int64_t i = 0; i < v->u.str.len; ++i) {
                    unsigned char ch = (unsigned char)v->u.str.data[i];
                    if (ch == '\n') sb_cstr(sb, "\\n");
                    else if (ch == '\t') sb_cstr(sb, "\\t");
                    else if (ch == '\r') sb_cstr(sb, "\\r");
                    else if (ch == '\\') sb_cstr(sb, "\\\\");
                    else if (ch == '"') sb_cstr(sb, "\\\"");
                    else sb_append(sb, (char*)&ch, 1);
                }
                sb_cstr(sb, "\"");
            }
            break;
        case TAG_TUPLE:
            sb_cstr(sb, "(");
            for (int64_t i = 0; i < v->u.tuple.len; ++i) {
                if (i > 0) sb_cstr(sb, ", ");
                format_val_rec(sb, v->u.tuple.items[i], 1);
            }
            sb_cstr(sb, ")");
            break;
        case TAG_NIL:
            sb_cstr(sb, "[]");
            break;
        case TAG_CONS: {
            sb_cstr(sb, "[");
            CmlVal cur = v;
            int first = 1;
            while (cur->tag == TAG_CONS) {
                if (!first) sb_cstr(sb, ", ");
                first = 0;
                format_val_rec(sb, cur->u.cons.head, 1);
                cur = cur->u.cons.tail;
            }
            sb_cstr(sb, "]");
            break;
        }
        case TAG_ADT:
            if (v->u.adt.arity == 0) {
                sb_cstr(sb, v->u.adt.name);
            } else {
                sb_cstr(sb, v->u.adt.name);
                for (int64_t i = 0; i < v->u.adt.arity; ++i) {
                    sb_cstr(sb, " ");
                    format_val_rec(sb, v->u.adt.fields[i], 1);
                }
            }
            break;
        case TAG_STRUCT:
            sb_cstr(sb, v->u.st.name);
            sb_cstr(sb, " { ");
            for (int64_t i = 0; i < v->u.st.nfields; ++i) {
                if (i > 0) sb_cstr(sb, ", ");
                sb_cstr(sb, v->u.st.fnames[i]);
                sb_cstr(sb, " = ");
                format_val_rec(sb, v->u.st.fvals[i], 1);
            }
            sb_cstr(sb, " }");
            break;
        case TAG_HEAP_PTR:
            snprintf(tmp, sizeof(tmp), "<ptr:%p>", (void*)v);
            sb_cstr(sb, tmp);
            break;
        case TAG_CLOSURE:
            sb_cstr(sb, "<fn>");
            break;
        case TAG_VEC:
            sb_cstr(sb, "Vec [");
            for (int64_t i = 0; i < v->u.vec.len; ++i) {
                if (i > 0) sb_cstr(sb, ", ");
                format_val_rec(sb, v->u.vec.items[i], 1);
            }
            sb_cstr(sb, "]");
            break;
        case TAG_DICT:
            sb_cstr(sb, "Dict {");
            for (int64_t i = 0; i < v->u.dict.len; ++i) {
                if (i > 0) sb_cstr(sb, ", ");
                format_val_rec(sb, v->u.dict.keys[i], 1);
                sb_cstr(sb, ": ");
                format_val_rec(sb, v->u.dict.vals[i], 1);
            }
            sb_cstr(sb, "}");
            break;
        case TAG_SET:
            sb_cstr(sb, "Set {");
            for (int64_t i = 0; i < v->u.set.len; ++i) {
                if (i > 0) sb_cstr(sb, ", ");
                format_val_rec(sb, v->u.set.items[i], 1);
            }
            sb_cstr(sb, "}");
            break;
        case TAG_CPTR:
            snprintf(tmp, sizeof(tmp), "<cptr:%p>", v->u.cptr.raw);
            sb_cstr(sb, tmp);
            break;
        default:
            sb_cstr(sb, "<obj>");
            break;
    }
}

static char* val_to_cstr(CmlVal v, int quote_top_str, int64_t* out_len) {
    StrBuf sb = {NULL, 0, 0};
    sb_append(&sb, "", 0);
    format_val_rec(&sb, v, quote_top_str);
    if (out_len) *out_len = (int64_t)sb.len;
    return sb.buf;
}

static int vals_equal(CmlVal a, CmlVal b) {
    if (a == b) return 1;
    if (!a || !b || a->tag != b->tag) return 0;
    switch (a->tag) {
        case TAG_UNIT:
        case TAG_NIL:
            return 1;
        case TAG_INT:
        case TAG_BOOL:
            return a->u.i == b->u.i;
        case TAG_FLOAT:
            return a->u.f == b->u.f;
        case TAG_STR:
            return a->u.str.len == b->u.str.len &&
                   (a->u.str.len == 0 || memcmp(a->u.str.data, b->u.str.data, (size_t)a->u.str.len) == 0);
        case TAG_TUPLE:
            if (a->u.tuple.len != b->u.tuple.len) return 0;
            for (int64_t i = 0; i < a->u.tuple.len; ++i) {
                if (!vals_equal(a->u.tuple.items[i], b->u.tuple.items[i])) return 0;
            }
            return 1;
        case TAG_CONS:
            return a->u.cons.len == b->u.cons.len &&
                   vals_equal(a->u.cons.head, b->u.cons.head) &&
                   vals_equal(a->u.cons.tail, b->u.cons.tail);
        case TAG_ADT:
            if (a->u.adt.tag_id != b->u.adt.tag_id || a->u.adt.arity != b->u.adt.arity) return 0;
            for (int64_t i = 0; i < a->u.adt.arity; ++i) {
                if (!vals_equal(a->u.adt.fields[i], b->u.adt.fields[i])) return 0;
            }
            return 1;
        case TAG_STRUCT:
            if (a->u.st.nfields != b->u.st.nfields) return 0;
            for (int64_t i = 0; i < a->u.st.nfields; ++i) {
                if (!vals_equal(a->u.st.fvals[i], b->u.st.fvals[i])) return 0;
            }
            return 1;
        case TAG_CPTR:
            return a->u.cptr.raw == b->u.cptr.raw;
        default:
            return 0;
    }
}

static int vals_cmp(CmlVal a, CmlVal b) {
    if (a->tag == TAG_INT && b->tag == TAG_INT) return (a->u.i > b->u.i) - (a->u.i < b->u.i);
    if (a->tag == TAG_FLOAT && b->tag == TAG_FLOAT) return (a->u.f > b->u.f) - (a->u.f < b->u.f);
    if (a->tag == TAG_STR && b->tag == TAG_STR) {
        int64_t m = a->u.str.len < b->u.str.len ? a->u.str.len : b->u.str.len;
        int c = m > 0 ? memcmp(a->u.str.data, b->u.str.data, (size_t)m) : 0;
        if (c != 0) return c;
        return (a->u.str.len > b->u.str.len) - (a->u.str.len < b->u.str.len);
    }
    if (a->tag == TAG_BOOL && b->tag == TAG_BOOL) return (a->u.i > b->u.i) - (a->u.i < b->u.i);
    rt_panic("cannot compare values");
    return 0;
}

/* Operators */
CmlVal cml_neg(CmlVal a) { return cml_int(-a->u.i); }
CmlVal cml_fneg(CmlVal a) { return cml_float(-a->u.f); }
CmlVal cml_bitnot(CmlVal a) { return cml_int(~a->u.i); }
CmlVal cml_not(CmlVal a) { return cml_bool(!a->u.i); }
CmlVal cml_add(CmlVal a, CmlVal b) { return cml_int(a->u.i + b->u.i); }
CmlVal cml_sub(CmlVal a, CmlVal b) { return cml_int(a->u.i - b->u.i); }
CmlVal cml_mul(CmlVal a, CmlVal b) { return cml_int(a->u.i * b->u.i); }
CmlVal cml_div(CmlVal a, CmlVal b) {
    if (b->u.i == 0) rt_panic("division by zero");
    return cml_int(a->u.i / b->u.i);
}
CmlVal cml_mod(CmlVal a, CmlVal b) {
    if (b->u.i == 0) rt_panic("modulo by zero");
    return cml_int(a->u.i % b->u.i);
}
CmlVal cml_fadd(CmlVal a, CmlVal b) { return cml_float(a->u.f + b->u.f); }
CmlVal cml_fsub(CmlVal a, CmlVal b) { return cml_float(a->u.f - b->u.f); }
CmlVal cml_fmul(CmlVal a, CmlVal b) { return cml_float(a->u.f * b->u.f); }
CmlVal cml_fdiv(CmlVal a, CmlVal b) { return cml_float(a->u.f / b->u.f); }
CmlVal cml_bitand(CmlVal a, CmlVal b) { return cml_int(a->u.i & b->u.i); }
CmlVal cml_bitor(CmlVal a, CmlVal b) { return cml_int(a->u.i | b->u.i); }
CmlVal cml_bitxor(CmlVal a, CmlVal b) { return cml_int(a->u.i ^ b->u.i); }
CmlVal cml_shl(CmlVal a, CmlVal b) { return cml_int(a->u.i << b->u.i); }
CmlVal cml_shr(CmlVal a, CmlVal b) { return cml_int(a->u.i >> b->u.i); }

CmlVal cml_concat(CmlVal a, CmlVal b) {
    if (a->tag != TAG_STR || b->tag != TAG_STR) rt_panic("++ requires strings");
    int64_t len = a->u.str.len + b->u.str.len;
    CmlObj* o = alloc_obj(TAG_STR);
    char* buf = (char*)malloc((size_t)len + 1);
    if (a->u.str.len > 0) memcpy(buf, a->u.str.data, (size_t)a->u.str.len);
    if (b->u.str.len > 0) memcpy(buf + a->u.str.len, b->u.str.data, (size_t)b->u.str.len);
    buf[len] = '\0';
    o->u.str.data = buf;
    o->u.str.len = len;
    return o;
}

CmlVal cml_eq(CmlVal a, CmlVal b) { return cml_bool(vals_equal(a, b)); }
CmlVal cml_neq(CmlVal a, CmlVal b) { return cml_bool(!vals_equal(a, b)); }
CmlVal cml_lt(CmlVal a, CmlVal b) { return cml_bool(vals_cmp(a, b) < 0); }
CmlVal cml_le(CmlVal a, CmlVal b) { return cml_bool(vals_cmp(a, b) <= 0); }
CmlVal cml_gt(CmlVal a, CmlVal b) { return cml_bool(vals_cmp(a, b) > 0); }
CmlVal cml_ge(CmlVal a, CmlVal b) { return cml_bool(vals_cmp(a, b) >= 0); }

/* Fields & Heap Pointers */
CmlVal cml_field_get(CmlVal obj, const char* fld) {
    if (!obj || obj->tag != TAG_STRUCT) rt_panic("field access on non-struct");
    for (int64_t i = 0; i < obj->u.st.nfields; ++i) {
        if (strcmp(obj->u.st.fnames[i], fld) == 0) return obj->u.st.fvals[i];
    }
    rt_panic("unknown struct field");
    return cml_unit();
}

CmlVal cml_field_set(CmlVal obj, const char* fld, CmlVal val) {
    if (!obj || obj->tag != TAG_STRUCT) rt_panic("field assign on non-struct");
    for (int64_t i = 0; i < obj->u.st.nfields; ++i) {
        if (strcmp(obj->u.st.fnames[i], fld) == 0) {
            obj->u.st.fvals[i] = val;
            return cml_unit();
        }
    }
    rt_panic("unknown struct field");
    return cml_unit();
}

CmlVal cml_new(CmlVal val) {
    CmlObj* o = alloc_obj(TAG_HEAP_PTR);
    o->u.ptr.alive = 1;
    o->u.ptr.is_stack = 0;
    o->u.ptr.val = val;
    o->u.ptr.slot = NULL;
    ++g_heap_live;
    return o;
}

CmlVal cml_close(CmlVal ptr) {
    if (!ptr || ptr->tag != TAG_HEAP_PTR) rt_panic("close expects pointer");
    if (ptr->u.ptr.is_stack) rt_panic("cannot close stack pointer");
    if (!ptr->u.ptr.alive) rt_panic("double-close detected");
    ptr->u.ptr.alive = 0;
    ptr->u.ptr.val = NULL;
    --g_heap_live;
    return cml_unit();
}

CmlVal cml_to_i32(CmlVal val) {
    if (val && val->tag == TAG_CLOSURE) {
        val = cml_apply1(val, cml_unit());
    }
    if (!val || val->tag != TAG_STR) rt_panic("i32 conversion expects string");
    const char* s = val->u.str.data;
    while (*s == ' ' || *s == '\t' || *s == '\r' || *s == '\n') s++;
    char* end = NULL;
    long long v = strtoll(s, &end, 10);
    if (end == s) rt_panic("i32 conversion: invalid integer");
    while (*end == ' ' || *end == '\t' || *end == '\r' || *end == '\n') end++;
    if (*end != '\0') rt_panic("i32 conversion: invalid integer");
    if (v < -2147483648LL || v > 2147483647LL) rt_panic("i32 out of range");
    return cml_int((int64_t)v);
}

CmlVal cml_check_fallible_main(CmlVal val) {
    if (!val || val->tag == TAG_UNIT) return cml_unit();
    if (val->tag == TAG_ADT) {
        if (strcmp(val->u.adt.name, "None") == 0) {
            fprintf(stderr, "error: None\n");
            exit(1);
        }
        if (strcmp(val->u.adt.name, "Err") == 0) {
            if (val->u.adt.arity > 0) {
                int64_t len = 0;
                char* s = val_to_cstr(val->u.adt.fields[0], 0, &len);
                fprintf(stderr, "error: ");
                fwrite(s, 1, (size_t)len, stderr);
                fputc('\n', stderr);
                free(s);
            } else {
                fprintf(stderr, "error: Err\n");
            }
            exit(1);
        }
    }
    return cml_unit();
}

static CmlVal ptr_read_inner(CmlVal ptr) {
    if (!ptr || ptr->tag != TAG_HEAP_PTR) rt_panic("dereference of non-pointer");
    if (!ptr->u.ptr.alive) rt_panic("use-after-free / dangling pointer access");
    return ptr->u.ptr.is_stack ? *(ptr->u.ptr.slot) : ptr->u.ptr.val;
}

CmlVal cml_deref(CmlVal ptr) { return ptr_read_inner(ptr); }

CmlVal cml_set_deref(CmlVal ptr, CmlVal val) {
    if (!ptr || ptr->tag != TAG_HEAP_PTR) rt_panic("deref assignment on non-pointer");
    if (!ptr->u.ptr.alive) rt_panic("use-after-free on deref write");
    if (ptr->u.ptr.is_stack) *(ptr->u.ptr.slot) = val;
    else ptr->u.ptr.val = val;
    return cml_unit();
}

CmlVal cml_ptr_get(CmlVal ptr, const char* fld) {
    return cml_field_get(ptr_read_inner(ptr), fld);
}

CmlVal cml_ptr_set(CmlVal ptr, const char* fld, CmlVal val) {
    return cml_field_set(ptr_read_inner(ptr), fld, val);
}

CmlVal cml_addr_of_cell(CmlVal* cell) {
    CmlObj* o = alloc_obj(TAG_HEAP_PTR);
    o->u.ptr.alive = 1;
    o->u.ptr.is_stack = 1;
    o->u.ptr.slot = cell;
    return o;
}

void cml_invalidate_cell(CmlVal ptr) {
    if (ptr && ptr->tag == TAG_HEAP_PTR && ptr->u.ptr.is_stack) ptr->u.ptr.alive = 0;
}

/* Pattern Matching */
int64_t cml_match_int(CmlVal v, int64_t target) { return v && v->tag == TAG_INT && v->u.i == target; }
int64_t cml_match_float(CmlVal v, double target) { return v && v->tag == TAG_FLOAT && v->u.f == target; }
int64_t cml_match_bool(CmlVal v, int64_t target) { return v && v->tag == TAG_BOOL && v->u.i == target; }
int64_t cml_match_str(CmlVal v, const char* s, int64_t len) {
    return v && v->tag == TAG_STR && v->u.str.len == len &&
           (len == 0 || memcmp(v->u.str.data, s, (size_t)len) == 0);
}
int64_t cml_match_unit(CmlVal v) { return v && v->tag == TAG_UNIT; }
int64_t cml_match_tuple(CmlVal v, int64_t arity) { return v && v->tag == TAG_TUPLE && v->u.tuple.len == arity; }
int64_t cml_match_list_len(CmlVal v, int64_t len) {
    if (!v) return 0;
    if (len == 0) return v->tag == TAG_NIL;
    return v->tag == TAG_CONS && v->u.cons.len == len;
}
int64_t cml_match_cons(CmlVal v) { return v && v->tag == TAG_CONS; }
int64_t cml_match_adt(CmlVal v, int64_t tag) { return v && v->tag == TAG_ADT && v->u.adt.tag_id == tag; }

CmlVal cml_tuple_get(CmlVal v, int64_t idx) { return v->u.tuple.items[idx]; }
CmlVal cml_list_get(CmlVal v, int64_t idx) {
    CmlVal cur = v;
    for (int64_t i = 0; i < idx; ++i) cur = cur->u.cons.tail;
    return cur->u.cons.head;
}
CmlVal cml_list_tail(CmlVal v, int64_t drop) {
    CmlVal cur = v;
    for (int64_t i = 0; i < drop; ++i) cur = cur->u.cons.tail;
    return cur;
}
CmlVal cml_adt_field(CmlVal v, int64_t idx) { return v->u.adt.fields[idx]; }
void cml_match_fail(void) { rt_panic("non-exhaustive pattern match"); }

/* Builtins */
static CmlVal bi_print(CmlVal* env, CmlVal* a) {
    (void)env;
    int64_t len = 0;
    char* s = val_to_cstr(a[0], 0, &len);
    fwrite(s, 1, (size_t)len, stdout);
    free(s);
    return cml_unit();
}

static CmlVal bi_println(CmlVal* env, CmlVal* a) {
    (void)env;
    int64_t len = 0;
    char* s = val_to_cstr(a[0], 0, &len);
    fwrite(s, 1, (size_t)len, stdout);
    putchar('\n');
    free(s);
    return cml_unit();
}

static CmlVal bi_to_string(CmlVal* env, CmlVal* a) {
    (void)env;
    int64_t len = 0;
    char* s = val_to_cstr(a[0], 0, &len);
    CmlVal res = cml_str(s, len);
    free(s);
    return res;
}

static CmlVal bi_not(CmlVal* env, CmlVal* a) { (void)env; return cml_not(a[0]); }
static CmlVal bi_abs(CmlVal* env, CmlVal* a) {
    (void)env;
    int64_t v = a[0]->u.i;
    return cml_int(v < 0 ? -v : v);
}
static CmlVal bi_int_of_float(CmlVal* env, CmlVal* a) { (void)env; return cml_int((int64_t)a[0]->u.f); }
static CmlVal bi_float_of_int(CmlVal* env, CmlVal* a) { (void)env; return cml_float((double)a[0]->u.i); }

static CmlVal bi_int_of_string(CmlVal* env, CmlVal* a) {
    (void)env;
    char* end = NULL;
    long long v = strtoll(a[0]->u.str.data, &end, 10);
    if (end == a[0]->u.str.data || *end != '\0') rt_panic("int_of_string: invalid integer");
    return cml_int((int64_t)v);
}

static CmlVal bi_float_of_string(CmlVal* env, CmlVal* a) {
    (void)env;
    char* end = NULL;
    double v = strtod(a[0]->u.str.data, &end);
    if (end == a[0]->u.str.data || *end != '\0') rt_panic("float_of_string: invalid float");
    return cml_float(v);
}

static CmlVal bi_str_len(CmlVal* env, CmlVal* a) { (void)env; return cml_int(a[0]->u.str.len); }

static CmlVal bi_str_sub(CmlVal* env, CmlVal* a) {
    (void)env;
    int64_t slen = a[0]->u.str.len;
    int64_t start = a[1]->u.i;
    int64_t count = a[2]->u.i;
    if (start < 0 || count < 0 || start + count > slen) rt_panic("str_sub out of range");
    return cml_str(a[0]->u.str.data + start, count);
}

static CmlVal bi_str_byte_at(CmlVal* env, CmlVal* a) {
    (void)env;
    int64_t idx = a[1]->u.i;
    if (idx < 0 || idx >= a[0]->u.str.len) return cml_int(-1);
    return cml_int((unsigned char)a[0]->u.str.data[idx]);
}

static CmlVal bi_char_from_code(CmlVal* env, CmlVal* a) {
    (void)env;
    int64_t c = a[0]->u.i;
    if (c < 0 || c > 255) rt_panic("char_from_code out of range");
    char ch = (char)c;
    return cml_str(&ch, 1);
}

static CmlVal bi_str_concat_list(CmlVal* env, CmlVal* a) {
    (void)env;
    StrBuf sb = {NULL, 0, 0};
    sb_append(&sb, "", 0);
    CmlVal cur = a[0];
    while (cur->tag == TAG_CONS) {
        CmlVal s = cur->u.cons.head;
        sb_append(&sb, s->u.str.data, (size_t)s->u.str.len);
        cur = cur->u.cons.tail;
    }
    CmlVal res = cml_str(sb.buf, (int64_t)sb.len);
    free(sb.buf);
    return res;
}

static CmlVal bi_list_len(CmlVal* env, CmlVal* a) {
    (void)env;
    if (a[0]->tag == TAG_NIL) return cml_int(0);
    if (a[0]->tag == TAG_CONS) return cml_int(a[0]->u.cons.len);
    rt_panic("list_len expects List");
    return cml_int(0);
}

static CmlVal bi_is_empty(CmlVal* env, CmlVal* a) {
    (void)env;
    return cml_bool(a[0]->tag == TAG_NIL);
}

static CmlVal bi_head(CmlVal* env, CmlVal* a) {
    (void)env;
    if (a[0]->tag != TAG_CONS) rt_panic("head of empty list");
    return a[0]->u.cons.head;
}

static CmlVal bi_tail(CmlVal* env, CmlVal* a) {
    (void)env;
    if (a[0]->tag != TAG_CONS) rt_panic("tail of empty list");
    return a[0]->u.cons.tail;
}

static CmlVal bi_list_nth(CmlVal* env, CmlVal* a) {
    (void)env;
    int64_t idx = a[1]->u.i;
    CmlVal cur = a[0];
    if (idx < 0) rt_panic("list_nth negative index");
    while (idx > 0 && cur->tag == TAG_CONS) {
        cur = cur->u.cons.tail;
        --idx;
    }
    if (cur->tag != TAG_CONS) rt_panic("list_nth out of bounds");
    return cur->u.cons.head;
}

static CmlVal bi_list_rev(CmlVal* env, CmlVal* a) {
    (void)env;
    CmlVal acc = cml_nil();
    CmlVal cur = a[0];
    while (cur->tag == TAG_CONS) {
        acc = cml_cons(cur->u.cons.head, acc);
        cur = cur->u.cons.tail;
    }
    return acc;
}

static CmlVal bi_list_append(CmlVal* env, CmlVal* a) {
    (void)env;
    CmlVal rev_a = bi_list_rev(NULL, &a[0]);
    CmlVal acc = a[1];
    CmlVal cur = rev_a;
    while (cur->tag == TAG_CONS) {
        acc = cml_cons(cur->u.cons.head, acc);
        cur = cur->u.cons.tail;
    }
    return acc;
}

static CmlVal bi_list_snoc(CmlVal* env, CmlVal* a) {
    (void)env;
    CmlVal single[2] = {a[0], cml_cons(a[1], cml_nil())};
    return bi_list_append(NULL, single);
}

static CmlVal bi_panic(CmlVal* env, CmlVal* a) {
    (void)env;
    rt_panic(a[0]->u.str.data);
    return cml_unit();
}

static CmlVal bi_read_file(CmlVal* env, CmlVal* a) {
    (void)env;
    FILE* f = fopen(a[0]->u.str.data, "rb");
    if (!f) rt_panic("read_file: could not open file");
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    char* buf = (char*)malloc((size_t)(sz > 0 ? sz : 0) + 1);
    size_t nr = sz > 0 ? fread(buf, 1, (size_t)sz, f) : 0;
    fclose(f);
    buf[nr] = '\0';
    CmlVal res = cml_str(buf, (int64_t)nr);
    free(buf);
    return res;
}

static CmlVal bi_write_file(CmlVal* env, CmlVal* a) {
    (void)env;
    FILE* f = fopen(a[0]->u.str.data, "wb");
    if (!f) rt_panic("write_file: could not open file");
    if (a[1]->u.str.len > 0) {
        fwrite(a[1]->u.str.data, 1, (size_t)a[1]->u.str.len, f);
    }
    fclose(f);
    return cml_unit();
}

static CmlVal bi_file_exists(CmlVal* env, CmlVal* a) {
    (void)env;
    FILE* f = fopen(a[0]->u.str.data, "rb");
    if (f) { fclose(f); return cml_bool(1); }
    return cml_bool(0);
}

static CmlVal bi_cli_args(CmlVal* env, CmlVal* a) {
    (void)env; (void)a;
    CmlVal acc = cml_nil();
    for (int i = g_argc - 1; i >= 1; --i) {
        acc = cml_cons(cml_cstr(g_argv[i]), acc);
    }
    return acc;
}

static CmlVal bi_sys_exec(CmlVal* env, CmlVal* a) {
    (void)env;
    int rc = system(a[0]->u.str.data);
#ifndef _WIN32
    if (rc != -1 && WIFEXITED(rc)) rc = WEXITSTATUS(rc);
#endif
    return cml_int((int64_t)rc);
}

static CmlVal bi_host_os(CmlVal* env, CmlVal* a) {
    (void)env; (void)a;
#if defined(_WIN32)
    return cml_cstr("windows");
#elif defined(__APPLE__)
    return cml_cstr("macos");
#elif defined(__linux__)
    return cml_cstr("linux");
#elif defined(__FreeBSD__)
    return cml_cstr("freebsd");
#else
    return cml_cstr("unknown");
#endif
}

static CmlVal bi_host_arch(CmlVal* env, CmlVal* a) {
    (void)env; (void)a;
#if defined(__aarch64__) || defined(_M_ARM64)
    return cml_cstr("arm64");
#elif defined(__x86_64__) || defined(_M_X64)
    return cml_cstr("x86_64");
#elif defined(__i386__) || defined(_M_IX86)
    return cml_cstr("x86");
#elif defined(__riscv) && defined(__riscv_xlen) && (__riscv_xlen == 64)
    return cml_cstr("riscv64");
#else
    return cml_cstr("unknown");
#endif
}

static CmlVal bi_heap_live_count(CmlVal* env, CmlVal* a) {
    (void)env; (void)a;
    return cml_int(g_heap_live);
}

static CmlVal bi_ptr_is_alive(CmlVal* env, CmlVal* a) {
    (void)env;
    return cml_bool(a[0] && a[0]->tag == TAG_HEAP_PTR && a[0]->u.ptr.alive);
}

static CmlVal bi_math_sqrt(CmlVal* env, CmlVal* a) { (void)env; return cml_float(sqrt(a[0]->u.f)); }
static CmlVal bi_math_sin(CmlVal* env, CmlVal* a) { (void)env; return cml_float(sin(a[0]->u.f)); }
static CmlVal bi_math_cos(CmlVal* env, CmlVal* a) { (void)env; return cml_float(cos(a[0]->u.f)); }
static CmlVal bi_math_floor(CmlVal* env, CmlVal* a) { (void)env; return cml_float(floor(a[0]->u.f)); }
static CmlVal bi_math_ceil(CmlVal* env, CmlVal* a) { (void)env; return cml_float(ceil(a[0]->u.f)); }
static CmlVal bi_math_atan(CmlVal* env, CmlVal* a) { (void)env; return cml_float(atan(a[0]->u.f)); }
static CmlVal bi_math_exp(CmlVal* env, CmlVal* a) { (void)env; return cml_float(exp(a[0]->u.f)); }
static CmlVal bi_math_log(CmlVal* env, CmlVal* a) { (void)env; return cml_float(log(a[0]->u.f)); }
static CmlVal bi_math_round(CmlVal* env, CmlVal* a) { (void)env; return cml_float(round(a[0]->u.f)); }
static CmlVal bi_math_pow(CmlVal* env, CmlVal* a) { (void)env; return cml_float(pow(a[0]->u.f, a[1]->u.f)); }

/* C FFI helpers */
CmlVal cml_cptr(void* p) {
    CmlObj* o = alloc_obj(TAG_CPTR);
    o->u.cptr.raw = p;
    return o;
}

int64_t cml_unbox_int(CmlVal v) {
    if (!v || v->tag != TAG_INT) rt_panic("FFI expected Int");
    return v->u.i;
}

double cml_unbox_float(CmlVal v) {
    if (!v || v->tag != TAG_FLOAT) rt_panic("FFI expected Float");
    return v->u.f;
}

int32_t cml_unbox_bool_i32(CmlVal v) {
    if (!v || v->tag != TAG_BOOL) rt_panic("FFI expected Bool");
    return v->u.i ? 1 : 0;
}

const char* cml_unbox_cstr(CmlVal v) {
    if (!v || v->tag != TAG_STR) rt_panic("FFI expected String");
    return v->u.str.data;
}

void* cml_unbox_cptr(CmlVal v) {
    if (!v || v->tag == TAG_UNIT) return NULL;
    if (v->tag == TAG_CPTR) return v->u.cptr.raw;
    if (v->tag == TAG_HEAP_PTR) return ptr_read_inner(v);
    rt_panic("FFI expected Ptr");
    return NULL;
}

static CmlVal bi_cptr_null(CmlVal* env, CmlVal* a) {
    (void)env; (void)a;
    return cml_cptr(NULL);
}

static CmlVal bi_cptr_is_null(CmlVal* env, CmlVal* a) {
    (void)env;
    if (!a[0] || a[0]->tag != TAG_CPTR) return cml_bool(a[0] == NULL);
    return cml_bool(a[0]->u.cptr.raw == NULL);
}

/* RC stats */
static CmlVal bi_rc_count(CmlVal* env, CmlVal* a) {
    (void)env;
    return cml_int(a[0] ? a[0]->rc : 0);
}

static CmlVal bi_rc_live_objects(CmlVal* env, CmlVal* a) {
    (void)env; (void)a;
    return cml_int(g_rc_live);
}

/* Vector builtins */
static CmlVal bi_vec_new(CmlVal* env, CmlVal* a) {
    (void)env; (void)a;
    CmlObj* o = alloc_obj(TAG_VEC);
    o->u.vec.len = 0;
    o->u.vec.cap = 0;
    o->u.vec.items = NULL;
    return o;
}

static void vec_push_raw(CmlObj* v, CmlVal item) {
    if (v->u.vec.len >= v->u.vec.cap) {
        int64_t nc = v->u.vec.cap ? v->u.vec.cap * 2 : 8;
        v->u.vec.items = (CmlVal*)realloc(v->u.vec.items, sizeof(CmlVal) * (size_t)nc);
        v->u.vec.cap = nc;
    }
    v->u.vec.items[v->u.vec.len++] = item;
}

static CmlVal bi_vec_push(CmlVal* env, CmlVal* a) {
    (void)env;
    if (!a[0] || a[0]->tag != TAG_VEC) rt_panic("vec_push expects Vector");
    vec_push_raw(a[0], a[1]);
    return cml_unit();
}

static CmlVal bi_vec_pop(CmlVal* env, CmlVal* a) {
    (void)env;
    if (!a[0] || a[0]->tag != TAG_VEC) rt_panic("vec_pop expects Vector");
    if (a[0]->u.vec.len <= 0) rt_panic("vec_pop on empty Vector");
    return a[0]->u.vec.items[--a[0]->u.vec.len];
}

static CmlVal bi_vec_get(CmlVal* env, CmlVal* a) {
    (void)env;
    if (!a[0] || a[0]->tag != TAG_VEC) rt_panic("vec_get expects Vector");
    int64_t idx = a[1]->u.i;
    if (idx < 0 || idx >= a[0]->u.vec.len) rt_panic("vec_get index out of bounds");
    return a[0]->u.vec.items[idx];
}

static CmlVal bi_vec_set(CmlVal* env, CmlVal* a) {
    (void)env;
    if (!a[0] || a[0]->tag != TAG_VEC) rt_panic("vec_set expects Vector");
    int64_t idx = a[1]->u.i;
    if (idx < 0 || idx >= a[0]->u.vec.len) rt_panic("vec_set index out of bounds");
    a[0]->u.vec.items[idx] = a[2];
    return cml_unit();
}

static CmlVal bi_vec_len(CmlVal* env, CmlVal* a) {
    (void)env;
    if (!a[0] || a[0]->tag != TAG_VEC) rt_panic("vec_len expects Vector");
    return cml_int(a[0]->u.vec.len);
}

static CmlVal bi_vec_to_list(CmlVal* env, CmlVal* a) {
    (void)env;
    if (!a[0] || a[0]->tag != TAG_VEC) rt_panic("vec_to_list expects Vector");
    return cml_list_make(a[0]->u.vec.len, a[0]->u.vec.items);
}

static CmlVal bi_vec_from_list(CmlVal* env, CmlVal* a) {
    (void)env;
    CmlVal v = bi_vec_new(NULL, NULL);
    CmlVal cur = a[0];
    while (cur && cur->tag == TAG_CONS) {
        vec_push_raw(v, cur->u.cons.head);
        cur = cur->u.cons.tail;
    }
    return v;
}

/* Dict builtins */
static CmlVal bi_dict_new(CmlVal* env, CmlVal* a) {
    (void)env; (void)a;
    CmlObj* o = alloc_obj(TAG_DICT);
    o->u.dict.len = 0;
    o->u.dict.cap = 0;
    o->u.dict.keys = NULL;
    o->u.dict.vals = NULL;
    return o;
}

static CmlVal bi_dict_set(CmlVal* env, CmlVal* a) {
    (void)env;
    CmlObj* d = a[0];
    if (!d || d->tag != TAG_DICT) rt_panic("dict_set expects Dict");
    for (int64_t i = 0; i < d->u.dict.len; ++i) {
        if (vals_equal(d->u.dict.keys[i], a[1])) {
            d->u.dict.vals[i] = a[2];
            return cml_unit();
        }
    }
    if (d->u.dict.len >= d->u.dict.cap) {
        int64_t nc = d->u.dict.cap ? d->u.dict.cap * 2 : 8;
        d->u.dict.keys = (CmlVal*)realloc(d->u.dict.keys, sizeof(CmlVal) * (size_t)nc);
        d->u.dict.vals = (CmlVal*)realloc(d->u.dict.vals, sizeof(CmlVal) * (size_t)nc);
        d->u.dict.cap = nc;
    }
    d->u.dict.keys[d->u.dict.len] = a[1];
    d->u.dict.vals[d->u.dict.len] = a[2];
    ++d->u.dict.len;
    return cml_unit();
}

static CmlVal bi_dict_get(CmlVal* env, CmlVal* a) {
    (void)env;
    CmlObj* d = a[0];
    if (!d || d->tag != TAG_DICT) rt_panic("dict_get expects Dict");
    for (int64_t i = 0; i < d->u.dict.len; ++i) {
        if (vals_equal(d->u.dict.keys[i], a[1])) return d->u.dict.vals[i];
    }
    rt_panic("dict_get: key not found");
    return cml_unit();
}

static CmlVal bi_dict_get_or(CmlVal* env, CmlVal* a) {
    (void)env;
    CmlObj* d = a[0];
    if (!d || d->tag != TAG_DICT) rt_panic("dict_get_or expects Dict");
    for (int64_t i = 0; i < d->u.dict.len; ++i) {
        if (vals_equal(d->u.dict.keys[i], a[1])) return d->u.dict.vals[i];
    }
    return a[2];
}

static CmlVal bi_dict_has(CmlVal* env, CmlVal* a) {
    (void)env;
    CmlObj* d = a[0];
    if (!d || d->tag != TAG_DICT) rt_panic("dict_has expects Dict");
    for (int64_t i = 0; i < d->u.dict.len; ++i) {
        if (vals_equal(d->u.dict.keys[i], a[1])) return cml_bool(1);
    }
    return cml_bool(0);
}

static CmlVal bi_dict_remove(CmlVal* env, CmlVal* a) {
    (void)env;
    CmlObj* d = a[0];
    if (!d || d->tag != TAG_DICT) rt_panic("dict_remove expects Dict");
    for (int64_t i = 0; i < d->u.dict.len; ++i) {
        if (vals_equal(d->u.dict.keys[i], a[1])) {
            for (int64_t j = i + 1; j < d->u.dict.len; ++j) {
                d->u.dict.keys[j - 1] = d->u.dict.keys[j];
                d->u.dict.vals[j - 1] = d->u.dict.vals[j];
            }
            --d->u.dict.len;
            return cml_bool(1);
        }
    }
    return cml_bool(0);
}

static CmlVal bi_dict_keys(CmlVal* env, CmlVal* a) {
    (void)env;
    CmlObj* d = a[0];
    if (!d || d->tag != TAG_DICT) rt_panic("dict_keys expects Dict");
    return cml_list_make(d->u.dict.len, d->u.dict.keys);
}

static CmlVal bi_dict_values(CmlVal* env, CmlVal* a) {
    (void)env;
    CmlObj* d = a[0];
    if (!d || d->tag != TAG_DICT) rt_panic("dict_values expects Dict");
    return cml_list_make(d->u.dict.len, d->u.dict.vals);
}

static CmlVal bi_dict_len(CmlVal* env, CmlVal* a) {
    (void)env;
    CmlObj* d = a[0];
    if (!d || d->tag != TAG_DICT) rt_panic("dict_len expects Dict");
    return cml_int(d->u.dict.len);
}

/* Set builtins */
static CmlVal bi_set_new(CmlVal* env, CmlVal* a) {
    (void)env; (void)a;
    CmlObj* o = alloc_obj(TAG_SET);
    o->u.set.len = 0;
    o->u.set.cap = 0;
    o->u.set.items = NULL;
    return o;
}

static CmlVal bi_set_add(CmlVal* env, CmlVal* a) {
    (void)env;
    CmlObj* s = a[0];
    if (!s || s->tag != TAG_SET) rt_panic("set_add expects Set");
    for (int64_t i = 0; i < s->u.set.len; ++i) {
        if (vals_equal(s->u.set.items[i], a[1])) return cml_bool(0);
    }
    if (s->u.set.len >= s->u.set.cap) {
        int64_t nc = s->u.set.cap ? s->u.set.cap * 2 : 8;
        s->u.set.items = (CmlVal*)realloc(s->u.set.items, sizeof(CmlVal) * (size_t)nc);
        s->u.set.cap = nc;
    }
    s->u.set.items[s->u.set.len++] = a[1];
    return cml_bool(1);
}

static CmlVal bi_set_has(CmlVal* env, CmlVal* a) {
    (void)env;
    CmlObj* s = a[0];
    if (!s || s->tag != TAG_SET) rt_panic("set_has expects Set");
    for (int64_t i = 0; i < s->u.set.len; ++i) {
        if (vals_equal(s->u.set.items[i], a[1])) return cml_bool(1);
    }
    return cml_bool(0);
}

static CmlVal bi_set_remove(CmlVal* env, CmlVal* a) {
    (void)env;
    CmlObj* s = a[0];
    if (!s || s->tag != TAG_SET) rt_panic("set_remove expects Set");
    for (int64_t i = 0; i < s->u.set.len; ++i) {
        if (vals_equal(s->u.set.items[i], a[1])) {
            for (int64_t j = i + 1; j < s->u.set.len; ++j) s->u.set.items[j - 1] = s->u.set.items[j];
            --s->u.set.len;
            return cml_bool(1);
        }
    }
    return cml_bool(0);
}

static CmlVal bi_set_len(CmlVal* env, CmlVal* a) {
    (void)env;
    if (!a[0] || a[0]->tag != TAG_SET) rt_panic("set_len expects Set");
    return cml_int(a[0]->u.set.len);
}

static CmlVal bi_set_values(CmlVal* env, CmlVal* a) {
    (void)env;
    if (!a[0] || a[0]->tag != TAG_SET) rt_panic("set_values expects Set");
    return cml_list_make(a[0]->u.set.len, a[0]->u.set.items);
}

CmlVal cml_iter_list(CmlVal col) {
    if (!col) return cml_nil();
    if (col->tag == TAG_NIL || col->tag == TAG_CONS) return col;
    if (col->tag == TAG_VEC) return cml_list_make(col->u.vec.len, col->u.vec.items);
    if (col->tag == TAG_SET) return cml_list_make(col->u.set.len, col->u.set.items);
    if (col->tag == TAG_DICT) {
        CmlVal acc = cml_nil();
        for (int64_t i = col->u.dict.len - 1; i >= 0; --i) {
            CmlVal pair[2] = {col->u.dict.keys[i], col->u.dict.vals[i]};
            acc = cml_cons(cml_tuple_make(2, pair), acc);
        }
        return acc;
    }
    if (col->tag == TAG_STR) {
        CmlVal acc = cml_nil();
        for (int64_t i = col->u.str.len - 1; i >= 0; --i) {
            acc = cml_cons(cml_str(&col->u.str.data[i], 1), acc);
        }
        return acc;
    }
    rt_panic("for each requires List, Vector, Dict, Set, or String");
    return cml_nil();
}

/* Extended String & List builtins */
static CmlVal bi_str_index_of(CmlVal* env, CmlVal* a) {
    (void)env;
    const char* hay = a[0]->u.str.data;
    int64_t hlen = a[0]->u.str.len;
    const char* ndl = a[1]->u.str.data;
    int64_t nlen = a[1]->u.str.len;
    if (nlen == 0) return cml_int(0);
    if (nlen > hlen) return cml_int(-1);
    for (int64_t i = 0; i <= hlen - nlen; ++i) {
        if (memcmp(hay + i, ndl, (size_t)nlen) == 0) return cml_int(i);
    }
    return cml_int(-1);
}

static CmlVal bi_str_split(CmlVal* env, CmlVal* a) {
    (void)env;
    const char* s = a[0]->u.str.data;
    int64_t slen = a[0]->u.str.len;
    const char* d = a[1]->u.str.data;
    int64_t dlen = a[1]->u.str.len;
    CmlVal v = bi_vec_new(NULL, NULL);
    if (dlen == 0) {
        for (int64_t i = 0; i < slen; ++i) vec_push_raw(v, cml_str(&s[i], 1));
        return cml_list_make(v->u.vec.len, v->u.vec.items);
    }
    int64_t start = 0;
    while (start <= slen) {
        int64_t found = -1;
        for (int64_t i = start; i <= slen - dlen; ++i) {
            if (memcmp(s + i, d, (size_t)dlen) == 0) { found = i; break; }
        }
        if (found < 0) {
            vec_push_raw(v, cml_str(s + start, slen - start));
            break;
        }
        vec_push_raw(v, cml_str(s + start, found - start));
        start = found + dlen;
    }
    return cml_list_make(v->u.vec.len, v->u.vec.items);
}

static CmlVal bi_str_trim(CmlVal* env, CmlVal* a) {
    (void)env;
    const char* s = a[0]->u.str.data;
    int64_t b = 0, e = a[0]->u.str.len;
    while (b < e && isspace((unsigned char)s[b])) ++b;
    while (e > b && isspace((unsigned char)s[e - 1])) --e;
    return cml_str(s + b, e - b);
}

static CmlVal bi_str_starts_with(CmlVal* env, CmlVal* a) {
    (void)env;
    int64_t sl = a[0]->u.str.len, pl = a[1]->u.str.len;
    return cml_bool(sl >= pl && (pl == 0 || memcmp(a[0]->u.str.data, a[1]->u.str.data, (size_t)pl) == 0));
}

static CmlVal bi_str_ends_with(CmlVal* env, CmlVal* a) {
    (void)env;
    int64_t sl = a[0]->u.str.len, pl = a[1]->u.str.len;
    return cml_bool(sl >= pl && (pl == 0 || memcmp(a[0]->u.str.data + (sl - pl), a[1]->u.str.data, (size_t)pl) == 0));
}

static CmlVal bi_str_upper(CmlVal* env, CmlVal* a) {
    (void)env;
    int64_t n = a[0]->u.str.len;
    char* buf = (char*)malloc((size_t)n + 1);
    for (int64_t i = 0; i < n; ++i) buf[i] = (char)toupper((unsigned char)a[0]->u.str.data[i]);
    buf[n] = '\0';
    CmlVal r = cml_str(buf, n);
    free(buf);
    return r;
}

static CmlVal bi_str_lower(CmlVal* env, CmlVal* a) {
    (void)env;
    int64_t n = a[0]->u.str.len;
    char* buf = (char*)malloc((size_t)n + 1);
    for (int64_t i = 0; i < n; ++i) buf[i] = (char)tolower((unsigned char)a[0]->u.str.data[i]);
    buf[n] = '\0';
    CmlVal r = cml_str(buf, n);
    free(buf);
    return r;
}

static CmlVal bi_str_replace(CmlVal* env, CmlVal* a) {
    (void)env;
    const char* s = a[0]->u.str.data;
    int64_t sl = a[0]->u.str.len;
    const char* from = a[1]->u.str.data;
    int64_t fl = a[1]->u.str.len;
    const char* to = a[2]->u.str.data;
    int64_t tl = a[2]->u.str.len;
    if (fl == 0) return a[0];
    StrBuf sb = {NULL, 0, 0};
    sb_append(&sb, "", 0);
    int64_t i = 0;
    while (i < sl) {
        if (i <= sl - fl && memcmp(s + i, from, (size_t)fl) == 0) {
            sb_append(&sb, to, (size_t)tl);
            i += fl;
        } else {
            sb_append(&sb, s + i, 1);
            ++i;
        }
    }
    CmlVal r = cml_str(sb.buf, (int64_t)sb.len);
    free(sb.buf);
    return r;
}

static CmlVal bi_is_valid_int(CmlVal* env, CmlVal* a) {
    (void)env;
    const char* s = a[0]->u.str.data;
    int64_t n = a[0]->u.str.len;
    if (n == 0) return cml_bool(0);
    char* end = NULL;
    (void)strtoll(s, &end, 10);
    return cml_bool(end == s + n);
}

static CmlVal bi_list_slice(CmlVal* env, CmlVal* a) {
    (void)env;
    int64_t start = a[1]->u.i;
    int64_t count = a[2]->u.i;
    int64_t total = (a[0]->tag == TAG_NIL) ? 0 : a[0]->u.cons.len;
    if (start < 0 || count < 0 || start > total) rt_panic("list_slice out of bounds");
    CmlVal cur = a[0];
    for (int64_t i = 0; i < start && cur->tag == TAG_CONS; ++i) cur = cur->u.cons.tail;
    CmlVal v = bi_vec_new(NULL, NULL);
    for (int64_t i = 0; i < count && cur->tag == TAG_CONS; ++i) {
        vec_push_raw(v, cur->u.cons.head);
        cur = cur->u.cons.tail;
    }
    return cml_list_make(v->u.vec.len, v->u.vec.items);
}

/* System, Time, IO & Networking builtins */
static CmlVal bi_read_line(CmlVal* env, CmlVal* a) {
    (void)env; (void)a;
    StrBuf sb = {NULL, 0, 0};
    sb_append(&sb, "", 0);
    int ch;
    while ((ch = getchar()) != EOF && ch != '\n') {
        char c = (char)ch;
        if (c != '\r') sb_append(&sb, &c, 1);
    }
    CmlVal r = cml_str(sb.buf, (int64_t)sb.len);
    free(sb.buf);
    return r;
}

static CmlVal bi_eprintln(CmlVal* env, CmlVal* a) {
    (void)env;
    int64_t len = 0;
    char* s = val_to_cstr(a[0], 0, &len);
    fwrite(s, 1, (size_t)len, stderr);
    fputc('\n', stderr);
    free(s);
    return cml_unit();
}

static CmlVal bi_env_get(CmlVal* env, CmlVal* a) {
    (void)env;
    const char* v = getenv(a[0]->u.str.data);
    return cml_cstr(v ? v : "");
}

static CmlVal bi_exit_with(CmlVal* env, CmlVal* a) {
    (void)env;
    exit((int)a[0]->u.i);
    return cml_unit();
}

static CmlVal bi_time_ms(CmlVal* env, CmlVal* a) {
    (void)env; (void)a;
#ifdef _WIN32
    static LARGE_INTEGER freq = {0};
    LARGE_INTEGER now;
    if (freq.QuadPart == 0) QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&now);
    return cml_int((int64_t)((now.QuadPart * 1000LL) / freq.QuadPart));
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return cml_int((int64_t)ts.tv_sec * 1000 + (int64_t)(ts.tv_nsec / 1000000));
#endif
}

static CmlVal bi_sleep_ms(CmlVal* env, CmlVal* a) {
    (void)env;
    int64_t ms = a[0]->u.i;
    if (ms > 0) {
#ifdef _WIN32
        Sleep((DWORD)ms);
#else
        struct timespec ts;
        ts.tv_sec = ms / 1000;
        ts.tv_nsec = (ms % 1000) * 1000000L;
        nanosleep(&ts, NULL);
#endif
    }
    return cml_unit();
}

static CmlVal bi_append_file(CmlVal* env, CmlVal* a) {
    (void)env;
    FILE* f = fopen(a[0]->u.str.data, "ab");
    if (!f) rt_panic("append_file failed");
    if (a[1]->u.str.len > 0) fwrite(a[1]->u.str.data, 1, (size_t)a[1]->u.str.len, f);
    fclose(f);
    return cml_unit();
}

static CmlVal bi_delete_file(CmlVal* env, CmlVal* a) {
    (void)env;
    return cml_bool(remove(a[0]->u.str.data) == 0);
}

static CmlVal bi_make_dir(CmlVal* env, CmlVal* a) {
    (void)env;
    const char* p = a[0]->u.str.data;
#ifdef _WIN32
    if (_mkdir(p) != 0 && errno != EEXIST) rt_panic("make_dir failed");
#else
    if (mkdir(p, 0755) != 0 && errno != EEXIST) rt_panic("make_dir failed");
#endif
    return cml_unit();
}

static CmlVal bi_is_dir(CmlVal* env, CmlVal* a) {
    (void)env;
#ifdef _WIN32
    struct _stat64 st;
    if (_stat64(a[0]->u.str.data, &st) != 0) return cml_bool(0);
    return cml_bool((st.st_mode & _S_IFMT) == _S_IFDIR);
#else
    struct stat st;
    if (stat(a[0]->u.str.data, &st) != 0) return cml_bool(0);
    return cml_bool(S_ISDIR(st.st_mode));
#endif
}

static CmlVal bi_list_dir(CmlVal* env, CmlVal* a) {
    (void)env;
#ifdef _WIN32
    const char* dir = a[0]->u.str.data;
    size_t dlen = strlen(dir);
    char* pat = (char*)malloc(dlen + 4);
    if (!pat) rt_panic("out of memory");
    memcpy(pat, dir, dlen);
    if (dlen > 0 && dir[dlen - 1] != '/' && dir[dlen - 1] != '\\') {
        pat[dlen++] = '\\';
    }
    pat[dlen++] = '*';
    pat[dlen] = '\0';
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pat, &fd);
    free(pat);
    if (h == INVALID_HANDLE_VALUE) {
        if (GetLastError() == ERROR_FILE_NOT_FOUND) return cml_nil();
        rt_panic("list_dir failed");
    }
    CmlVal v = bi_vec_new(NULL, NULL);
    do {
        if (strcmp(fd.cFileName, ".") == 0 || strcmp(fd.cFileName, "..") == 0) continue;
        vec_push_raw(v, cml_cstr(fd.cFileName));
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return cml_list_make(v->u.vec.len, v->u.vec.items);
#else
    DIR* d = opendir(a[0]->u.str.data);
    if (!d) rt_panic("list_dir failed");
    CmlVal v = bi_vec_new(NULL, NULL);
    struct dirent* ent;
    while ((ent = readdir(d)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
        vec_push_raw(v, cml_cstr(ent->d_name));
    }
    closedir(d);
    return cml_list_make(v->u.vec.len, v->u.vec.items);
#endif
}

static CmlVal bi_file_size(CmlVal* env, CmlVal* a) {
    (void)env;
#ifdef _WIN32
    struct _stat64 st;
    if (_stat64(a[0]->u.str.data, &st) != 0) rt_panic("file_size failed");
    return cml_int((int64_t)st.st_size);
#else
    struct stat st;
    if (stat(a[0]->u.str.data, &st) != 0) rt_panic("file_size failed");
    return cml_int((int64_t)st.st_size);
#endif
}

static CmlVal bi_copy_file(CmlVal* env, CmlVal* a) {
    (void)env;
    FILE* src = fopen(a[0]->u.str.data, "rb");
    if (!src) rt_panic("copy_file: open src failed");
    FILE* dst = fopen(a[1]->u.str.data, "wb");
    if (!dst) { fclose(src); rt_panic("copy_file: open dst failed"); }
    char buf[8192];
    size_t nr;
    while ((nr = fread(buf, 1, sizeof(buf), src)) > 0) fwrite(buf, 1, nr, dst);
    fclose(src);
    fclose(dst);
    return cml_unit();
}

static CmlVal bi_rename_file(CmlVal* env, CmlVal* a) {
    (void)env;
    if (rename(a[0]->u.str.data, a[1]->u.str.data) != 0) rt_panic("rename_file failed");
    return cml_unit();
}

#define MAX_OPEN_FILES 256
static FILE* g_open_files[MAX_OPEN_FILES] = {0};

static CmlVal bi_file_open(CmlVal* env, CmlVal* a) {
    (void)env;
    const char* path = a[0]->u.str.data;
    const char* mode = a[1]->u.str.data;
    const char* cm = "rb";
    if (strcmp(mode, "r") == 0) cm = "rb";
    else if (strcmp(mode, "w") == 0) cm = "wb";
    else if (strcmp(mode, "a") == 0) cm = "ab";
    else if (strcmp(mode, "rw") == 0) cm = "r+b";
    else rt_panic("file_open: invalid mode");
    FILE* fp = fopen(path, cm);
    if (!fp) rt_panic("file_open failed");
    for (int i = 1; i < MAX_OPEN_FILES; ++i) {
        if (!g_open_files[i]) { g_open_files[i] = fp; return cml_int(i); }
    }
    fclose(fp);
    rt_panic("too many open files");
    return cml_int(0);
}

static FILE* get_open_file(int64_t id) {
    if (id <= 0 || id >= MAX_OPEN_FILES || !g_open_files[id]) rt_panic("invalid file handle");
    return g_open_files[id];
}

static CmlVal bi_file_read_line(CmlVal* env, CmlVal* a) {
    (void)env;
    FILE* fp = get_open_file(a[0]->u.i);
    StrBuf sb = {NULL, 0, 0};
    sb_append(&sb, "", 0);
    int ch;
    while ((ch = fgetc(fp)) != EOF && ch != '\n') {
        char c = (char)ch;
        if (c != '\r') sb_append(&sb, &c, 1);
    }
    CmlVal r = cml_str(sb.buf, (int64_t)sb.len);
    free(sb.buf);
    return r;
}

static CmlVal bi_file_read_all(CmlVal* env, CmlVal* a) {
    (void)env;
    FILE* fp = get_open_file(a[0]->u.i);
    StrBuf sb = {NULL, 0, 0};
    sb_append(&sb, "", 0);
    char buf[4096];
    size_t nr;
    while ((nr = fread(buf, 1, sizeof(buf), fp)) > 0) sb_append(&sb, buf, nr);
    CmlVal r = cml_str(sb.buf, (int64_t)sb.len);
    free(sb.buf);
    return r;
}

static CmlVal bi_file_write(CmlVal* env, CmlVal* a) {
    (void)env;
    FILE* fp = get_open_file(a[0]->u.i);
    if (a[1]->u.str.len > 0) fwrite(a[1]->u.str.data, 1, (size_t)a[1]->u.str.len, fp);
    return cml_unit();
}

static CmlVal bi_file_close(CmlVal* env, CmlVal* a) {
    (void)env;
    int64_t id = a[0]->u.i;
    if (id > 0 && id < MAX_OPEN_FILES && g_open_files[id]) {
        fclose(g_open_files[id]);
        g_open_files[id] = NULL;
    }
    return cml_unit();
}

#define MAX_OPEN_DIRS 256
#ifdef _WIN32
typedef struct {
    HANDLE h;
    WIN32_FIND_DATAA fd;
    int has_pending;
    int active;
} CmlDirHandle;
static CmlDirHandle g_open_dirs[MAX_OPEN_DIRS] = {0};

static CmlVal bi_dir_open(CmlVal* env, CmlVal* a) {
    (void)env;
    const char* dir = a[0]->u.str.data;
    size_t dlen = strlen(dir);
    char* pat = (char*)malloc(dlen + 4);
    if (!pat) rt_panic("out of memory");
    memcpy(pat, dir, dlen);
    if (dlen > 0 && dir[dlen - 1] != '/' && dir[dlen - 1] != '\\') {
        pat[dlen++] = '\\';
    }
    pat[dlen++] = '*';
    pat[dlen] = '\0';
    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pat, &fd);
    free(pat);
    if (h == INVALID_HANDLE_VALUE) rt_panic("dir_open failed");
    for (int i = 1; i < MAX_OPEN_DIRS; ++i) {
        if (!g_open_dirs[i].active) {
            g_open_dirs[i].h = h;
            g_open_dirs[i].fd = fd;
            g_open_dirs[i].has_pending = 1;
            g_open_dirs[i].active = 1;
            return cml_int(i);
        }
    }
    FindClose(h);
    rt_panic("too many open dirs");
    return cml_int(0);
}

static CmlVal bi_dir_read(CmlVal* env, CmlVal* a) {
    (void)env;
    int64_t id = a[0]->u.i;
    if (id <= 0 || id >= MAX_OPEN_DIRS || !g_open_dirs[id].active) rt_panic("invalid dir handle");
    CmlDirHandle* dh = &g_open_dirs[id];
    while (dh->has_pending) {
        char name[MAX_PATH];
        memcpy(name, dh->fd.cFileName, sizeof(name));
        name[MAX_PATH - 1] = '\0';
        dh->has_pending = FindNextFileA(dh->h, &dh->fd) ? 1 : 0;
        if (strcmp(name, ".") == 0 || strcmp(name, "..") == 0) continue;
        return cml_cstr(name);
    }
    return cml_cstr("");
}

static CmlVal bi_dir_close(CmlVal* env, CmlVal* a) {
    (void)env;
    int64_t id = a[0]->u.i;
    if (id > 0 && id < MAX_OPEN_DIRS && g_open_dirs[id].active) {
        if (g_open_dirs[id].h != INVALID_HANDLE_VALUE) FindClose(g_open_dirs[id].h);
        g_open_dirs[id].active = 0;
        g_open_dirs[id].has_pending = 0;
    }
    return cml_unit();
}
#else
static DIR* g_open_dirs[MAX_OPEN_DIRS] = {0};

static CmlVal bi_dir_open(CmlVal* env, CmlVal* a) {
    (void)env;
    DIR* d = opendir(a[0]->u.str.data);
    if (!d) rt_panic("dir_open failed");
    for (int i = 1; i < MAX_OPEN_DIRS; ++i) {
        if (!g_open_dirs[i]) { g_open_dirs[i] = d; return cml_int(i); }
    }
    closedir(d);
    rt_panic("too many open dirs");
    return cml_int(0);
}

static CmlVal bi_dir_read(CmlVal* env, CmlVal* a) {
    (void)env;
    int64_t id = a[0]->u.i;
    if (id <= 0 || id >= MAX_OPEN_DIRS || !g_open_dirs[id]) rt_panic("invalid dir handle");
    struct dirent* ent;
    while ((ent = readdir(g_open_dirs[id])) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
        return cml_cstr(ent->d_name);
    }
    return cml_cstr("");
}

static CmlVal bi_dir_close(CmlVal* env, CmlVal* a) {
    (void)env;
    int64_t id = a[0]->u.i;
    if (id > 0 && id < MAX_OPEN_DIRS && g_open_dirs[id]) {
        closedir(g_open_dirs[id]);
        g_open_dirs[id] = NULL;
    }
    return cml_unit();
}
#endif

static CmlVal bi_check_fallible_main(CmlVal* env, CmlVal* a) {
    (void)env;
    return cml_check_fallible_main(a[0]);
}

/* Networking builtins */
static void ensure_winsock(void) {
#ifdef _WIN32
    static int inited = 0;
    if (!inited) {
        WSADATA wsa;
        if (WSAStartup(MAKEWORD(2, 2), &wsa) != 0) rt_panic("WSAStartup failed");
        inited = 1;
    }
#endif
}

static void close_sock_fd(int fd) {
    if (fd < 0) return;
#ifdef _WIN32
    closesocket((SOCKET)fd);
#else
    close(fd);
#endif
}

static int sock_interrupted(void) {
#ifdef _WIN32
    return WSAGetLastError() == WSAEINTR;
#else
    return errno == EINTR;
#endif
}

static void config_nosigpipe(int fd) {
#ifdef SO_NOSIGPIPE
    int yes = 1;
    setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, (const char*)&yes, sizeof(yes));
#elif !defined(_WIN32)
    (void)fd;
    signal(SIGPIPE, SIG_IGN);
#else
    (void)fd;
#endif
}

static CmlVal bi_tcp_listen(CmlVal* env, CmlVal* a) {
    (void)env;
    ensure_winsock();
    const char* host = a[0]->u.str.data;
    int64_t port = a[1]->u.i;
    if (port < 0 || port > 65535) rt_panic("tcp_listen port out of range");
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_INET;
    hints.ai_socktype = SOCK_STREAM;
    hints.ai_flags = AI_PASSIVE;
    char pbuf[16];
    snprintf(pbuf, sizeof(pbuf), "%lld", (long long)port);
    struct addrinfo* res = NULL;
    if (getaddrinfo(host[0] ? host : NULL, pbuf, &hints, &res) != 0 || !res) rt_panic("tcp_listen getaddrinfo failed");
    int fd = -1;
    for (struct addrinfo* p = res; p; p = p->ai_next) {
        fd = (int)socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (fd < 0) continue;
        int yes = 1;
        setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, (const char*)&yes, sizeof(yes));
        config_nosigpipe(fd);
        if (bind(fd, p->ai_addr, (int)p->ai_addrlen) == 0 && listen(fd, 64) == 0) break;
        close_sock_fd(fd);
        fd = -1;
    }
    freeaddrinfo(res);
    if (fd < 0) rt_panic("tcp_listen failed");
    return cml_int(fd);
}

static CmlVal bi_tcp_local_port(CmlVal* env, CmlVal* a) {
    (void)env;
    struct sockaddr_in addr;
    socklen_t len = sizeof(addr);
    if (getsockname((int)a[0]->u.i, (struct sockaddr*)&addr, &len) != 0) rt_panic("tcp_local_port failed");
    return cml_int((int64_t)ntohs(addr.sin_port));
}

static CmlVal bi_tcp_accept(CmlVal* env, CmlVal* a) {
    (void)env;
    int cfd = (int)accept((int)a[0]->u.i, NULL, NULL);
    if (cfd < 0) rt_panic("tcp_accept failed");
    config_nosigpipe(cfd);
    return cml_int(cfd);
}

static CmlVal bi_tcp_connect(CmlVal* env, CmlVal* a) {
    (void)env;
    ensure_winsock();
    const char* host = a[0]->u.str.data;
    int64_t port = a[1]->u.i;
    if (port <= 0 || port > 65535) rt_panic("tcp_connect port out of range");
    struct addrinfo hints;
    memset(&hints, 0, sizeof(hints));
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    char pbuf[16];
    snprintf(pbuf, sizeof(pbuf), "%lld", (long long)port);
    struct addrinfo* res = NULL;
    if (getaddrinfo(host, pbuf, &hints, &res) != 0 || !res) rt_panic("tcp_connect getaddrinfo failed");
    int fd = -1;
    for (struct addrinfo* p = res; p; p = p->ai_next) {
        fd = (int)socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (fd < 0) continue;
        config_nosigpipe(fd);
        if (connect(fd, p->ai_addr, (int)p->ai_addrlen) == 0) break;
        close_sock_fd(fd);
        fd = -1;
    }
    freeaddrinfo(res);
    if (fd < 0) rt_panic("tcp_connect failed");
    return cml_int(fd);
}

static CmlVal bi_sock_send(CmlVal* env, CmlVal* a) {
    (void)env;
    int fd = (int)a[0]->u.i;
    const char* data = a[1]->u.str.data;
    int64_t len = a[1]->u.str.len;
    int64_t total = 0;
    while (total < len) {
#ifdef MSG_NOSIGNAL
        ssize_t n = send(fd, data + total, (int)(len - total), MSG_NOSIGNAL);
#else
        ssize_t n = send(fd, data + total, (int)(len - total), 0);
#endif
        if (n < 0) { if (sock_interrupted()) continue; rt_panic("sock_send failed"); }
        total += (int64_t)n;
    }
    return cml_int(total);
}

static CmlVal bi_sock_recv(CmlVal* env, CmlVal* a) {
    (void)env;
    int fd = (int)a[0]->u.i;
    int64_t maxb = a[1]->u.i;
    if (maxb <= 0) return cml_str("", 0);
    char* buf = (char*)malloc((size_t)maxb);
    ssize_t n;
    do { n = recv(fd, buf, (int)maxb, 0); } while (n < 0 && sock_interrupted());
    if (n < 0) { free(buf); rt_panic("sock_recv failed"); }
    CmlVal r = cml_str(buf, (int64_t)n);
    free(buf);
    return r;
}

static CmlVal bi_sock_recv_all(CmlVal* env, CmlVal* a) {
    (void)env;
    int fd = (int)a[0]->u.i;
    int64_t maxb = a[1]->u.i;
    StrBuf sb = {NULL, 0, 0};
    sb_append(&sb, "", 0);
    char chunk[4096];
    while (maxb <= 0 || (int64_t)sb.len < maxb) {
        size_t req = sizeof(chunk);
        if (maxb > 0 && (size_t)(maxb - (int64_t)sb.len) < req) req = (size_t)(maxb - (int64_t)sb.len);
        ssize_t n = recv(fd, chunk, (int)req, 0);
        if (n < 0) { if (sock_interrupted()) continue; free(sb.buf); rt_panic("sock_recv_all failed"); }
        if (n == 0) break;
        sb_append(&sb, chunk, (size_t)n);
    }
    CmlVal r = cml_str(sb.buf, (int64_t)sb.len);
    free(sb.buf);
    return r;
}

static CmlVal bi_sock_close(CmlVal* env, CmlVal* a) {
    (void)env;
    close_sock_fd((int)a[0]->u.i);
    return cml_unit();
}

CmlVal cml_builtin_closure(const char* name) {
    if (strcmp(name, "print") == 0) return cml_closure(bi_print, 1, 0, NULL);
    if (strcmp(name, "println") == 0) return cml_closure(bi_println, 1, 0, NULL);
    if (strcmp(name, "to_string") == 0) return cml_closure(bi_to_string, 1, 0, NULL);
    if (strcmp(name, "not") == 0) return cml_closure(bi_not, 1, 0, NULL);
    if (strcmp(name, "abs") == 0) return cml_closure(bi_abs, 1, 0, NULL);
    if (strcmp(name, "int_of_float") == 0) return cml_closure(bi_int_of_float, 1, 0, NULL);
    if (strcmp(name, "float_of_int") == 0) return cml_closure(bi_float_of_int, 1, 0, NULL);
    if (strcmp(name, "int_of_string") == 0) return cml_closure(bi_int_of_string, 1, 0, NULL);
    if (strcmp(name, "float_of_string") == 0) return cml_closure(bi_float_of_string, 1, 0, NULL);
    if (strcmp(name, "str_len") == 0) return cml_closure(bi_str_len, 1, 0, NULL);
    if (strcmp(name, "str_sub") == 0) return cml_closure(bi_str_sub, 3, 0, NULL);
    if (strcmp(name, "str_byte_at") == 0) return cml_closure(bi_str_byte_at, 2, 0, NULL);
    if (strcmp(name, "char_from_code") == 0) return cml_closure(bi_char_from_code, 1, 0, NULL);
    if (strcmp(name, "str_concat_list") == 0) return cml_closure(bi_str_concat_list, 1, 0, NULL);
    if (strcmp(name, "list_len") == 0) return cml_closure(bi_list_len, 1, 0, NULL);
    if (strcmp(name, "is_empty") == 0) return cml_closure(bi_is_empty, 1, 0, NULL);
    if (strcmp(name, "head") == 0) return cml_closure(bi_head, 1, 0, NULL);
    if (strcmp(name, "tail") == 0) return cml_closure(bi_tail, 1, 0, NULL);
    if (strcmp(name, "list_nth") == 0) return cml_closure(bi_list_nth, 2, 0, NULL);
    if (strcmp(name, "list_rev") == 0) return cml_closure(bi_list_rev, 1, 0, NULL);
    if (strcmp(name, "list_append") == 0) return cml_closure(bi_list_append, 2, 0, NULL);
    if (strcmp(name, "list_snoc") == 0) return cml_closure(bi_list_snoc, 2, 0, NULL);
    if (strcmp(name, "panic") == 0) return cml_closure(bi_panic, 1, 0, NULL);
    if (strcmp(name, "read_file") == 0) return cml_closure(bi_read_file, 1, 0, NULL);
    if (strcmp(name, "write_file") == 0) return cml_closure(bi_write_file, 2, 0, NULL);
    if (strcmp(name, "file_exists") == 0) return cml_closure(bi_file_exists, 1, 0, NULL);
    if (strcmp(name, "cli_args") == 0) return cml_closure(bi_cli_args, 1, 0, NULL);
    if (strcmp(name, "sys_exec") == 0) return cml_closure(bi_sys_exec, 1, 0, NULL);
    if (strcmp(name, "host_os") == 0) return cml_closure(bi_host_os, 1, 0, NULL);
    if (strcmp(name, "host_arch") == 0) return cml_closure(bi_host_arch, 1, 0, NULL);
    if (strcmp(name, "heap_live_count") == 0) return cml_closure(bi_heap_live_count, 1, 0, NULL);
    if (strcmp(name, "ptr_is_alive") == 0) return cml_closure(bi_ptr_is_alive, 1, 0, NULL);
    if (strcmp(name, "sqrt") == 0) return cml_closure(bi_math_sqrt, 1, 0, NULL);
    if (strcmp(name, "sin") == 0) return cml_closure(bi_math_sin, 1, 0, NULL);
    if (strcmp(name, "cos") == 0) return cml_closure(bi_math_cos, 1, 0, NULL);
    if (strcmp(name, "floor") == 0) return cml_closure(bi_math_floor, 1, 0, NULL);
    if (strcmp(name, "ceil") == 0) return cml_closure(bi_math_ceil, 1, 0, NULL);
    if (strcmp(name, "atan") == 0) return cml_closure(bi_math_atan, 1, 0, NULL);
    if (strcmp(name, "exp") == 0) return cml_closure(bi_math_exp, 1, 0, NULL);
    if (strcmp(name, "log") == 0) return cml_closure(bi_math_log, 1, 0, NULL);
    if (strcmp(name, "round") == 0) return cml_closure(bi_math_round, 1, 0, NULL);
    if (strcmp(name, "pow") == 0) return cml_closure(bi_math_pow, 2, 0, NULL);
    if (strcmp(name, "cptr_null") == 0) return cml_closure(bi_cptr_null, 1, 0, NULL);
    if (strcmp(name, "cptr_is_null") == 0) return cml_closure(bi_cptr_is_null, 1, 0, NULL);
    if (strcmp(name, "rc_count") == 0) return cml_closure(bi_rc_count, 1, 0, NULL);
    if (strcmp(name, "rc_live_objects") == 0) return cml_closure(bi_rc_live_objects, 1, 0, NULL);
    if (strcmp(name, "vec_new") == 0) return cml_closure(bi_vec_new, 1, 0, NULL);
    if (strcmp(name, "vec_push") == 0) return cml_closure(bi_vec_push, 2, 0, NULL);
    if (strcmp(name, "vec_pop") == 0) return cml_closure(bi_vec_pop, 1, 0, NULL);
    if (strcmp(name, "vec_get") == 0) return cml_closure(bi_vec_get, 2, 0, NULL);
    if (strcmp(name, "vec_set") == 0) return cml_closure(bi_vec_set, 3, 0, NULL);
    if (strcmp(name, "vec_len") == 0) return cml_closure(bi_vec_len, 1, 0, NULL);
    if (strcmp(name, "vec_to_list") == 0) return cml_closure(bi_vec_to_list, 1, 0, NULL);
    if (strcmp(name, "vec_from_list") == 0) return cml_closure(bi_vec_from_list, 1, 0, NULL);
    if (strcmp(name, "dict_new") == 0) return cml_closure(bi_dict_new, 1, 0, NULL);
    if (strcmp(name, "dict_set") == 0) return cml_closure(bi_dict_set, 3, 0, NULL);
    if (strcmp(name, "dict_get") == 0) return cml_closure(bi_dict_get, 2, 0, NULL);
    if (strcmp(name, "dict_get_or") == 0) return cml_closure(bi_dict_get_or, 3, 0, NULL);
    if (strcmp(name, "dict_has") == 0) return cml_closure(bi_dict_has, 2, 0, NULL);
    if (strcmp(name, "dict_remove") == 0) return cml_closure(bi_dict_remove, 2, 0, NULL);
    if (strcmp(name, "dict_keys") == 0) return cml_closure(bi_dict_keys, 1, 0, NULL);
    if (strcmp(name, "dict_values") == 0) return cml_closure(bi_dict_values, 1, 0, NULL);
    if (strcmp(name, "dict_len") == 0) return cml_closure(bi_dict_len, 1, 0, NULL);
    if (strcmp(name, "set_new") == 0) return cml_closure(bi_set_new, 1, 0, NULL);
    if (strcmp(name, "set_add") == 0) return cml_closure(bi_set_add, 2, 0, NULL);
    if (strcmp(name, "set_has") == 0) return cml_closure(bi_set_has, 2, 0, NULL);
    if (strcmp(name, "set_remove") == 0) return cml_closure(bi_set_remove, 2, 0, NULL);
    if (strcmp(name, "set_len") == 0) return cml_closure(bi_set_len, 1, 0, NULL);
    if (strcmp(name, "set_values") == 0) return cml_closure(bi_set_values, 1, 0, NULL);
    if (strcmp(name, "str_index_of") == 0) return cml_closure(bi_str_index_of, 2, 0, NULL);
    if (strcmp(name, "str_split") == 0) return cml_closure(bi_str_split, 2, 0, NULL);
    if (strcmp(name, "str_trim") == 0) return cml_closure(bi_str_trim, 1, 0, NULL);
    if (strcmp(name, "str_starts_with") == 0) return cml_closure(bi_str_starts_with, 2, 0, NULL);
    if (strcmp(name, "str_ends_with") == 0) return cml_closure(bi_str_ends_with, 2, 0, NULL);
    if (strcmp(name, "str_upper") == 0) return cml_closure(bi_str_upper, 1, 0, NULL);
    if (strcmp(name, "str_lower") == 0) return cml_closure(bi_str_lower, 1, 0, NULL);
    if (strcmp(name, "str_replace") == 0) return cml_closure(bi_str_replace, 3, 0, NULL);
    if (strcmp(name, "is_valid_int") == 0) return cml_closure(bi_is_valid_int, 1, 0, NULL);
    if (strcmp(name, "list_slice") == 0) return cml_closure(bi_list_slice, 3, 0, NULL);
    if (strcmp(name, "read_line") == 0) return cml_closure(bi_read_line, 1, 0, NULL);
    if (strcmp(name, "eprintln") == 0) return cml_closure(bi_eprintln, 1, 0, NULL);
    if (strcmp(name, "env_get") == 0) return cml_closure(bi_env_get, 1, 0, NULL);
    if (strcmp(name, "exit_with") == 0) return cml_closure(bi_exit_with, 1, 0, NULL);
    if (strcmp(name, "time_ms") == 0) return cml_closure(bi_time_ms, 1, 0, NULL);
    if (strcmp(name, "sleep_ms") == 0) return cml_closure(bi_sleep_ms, 1, 0, NULL);
    if (strcmp(name, "append_file") == 0) return cml_closure(bi_append_file, 2, 0, NULL);
    if (strcmp(name, "delete_file") == 0) return cml_closure(bi_delete_file, 1, 0, NULL);
    if (strcmp(name, "make_dir") == 0) return cml_closure(bi_make_dir, 1, 0, NULL);
    if (strcmp(name, "is_dir") == 0) return cml_closure(bi_is_dir, 1, 0, NULL);
    if (strcmp(name, "list_dir") == 0) return cml_closure(bi_list_dir, 1, 0, NULL);
    if (strcmp(name, "file_size") == 0) return cml_closure(bi_file_size, 1, 0, NULL);
    if (strcmp(name, "copy_file") == 0) return cml_closure(bi_copy_file, 2, 0, NULL);
    if (strcmp(name, "rename_file") == 0) return cml_closure(bi_rename_file, 2, 0, NULL);
    if (strcmp(name, "file_open") == 0) return cml_closure(bi_file_open, 2, 0, NULL);
    if (strcmp(name, "file_read_line") == 0) return cml_closure(bi_file_read_line, 1, 0, NULL);
    if (strcmp(name, "file_read_all") == 0) return cml_closure(bi_file_read_all, 1, 0, NULL);
    if (strcmp(name, "file_write") == 0) return cml_closure(bi_file_write, 2, 0, NULL);
    if (strcmp(name, "file_close") == 0) return cml_closure(bi_file_close, 1, 0, NULL);
    if (strcmp(name, "dir_open") == 0) return cml_closure(bi_dir_open, 1, 0, NULL);
    if (strcmp(name, "dir_read") == 0) return cml_closure(bi_dir_read, 1, 0, NULL);
    if (strcmp(name, "dir_close") == 0) return cml_closure(bi_dir_close, 1, 0, NULL);
    if (strcmp(name, "__check_fallible_main") == 0) return cml_closure(bi_check_fallible_main, 1, 0, NULL);
    if (strcmp(name, "tcp_listen") == 0) return cml_closure(bi_tcp_listen, 2, 0, NULL);
    if (strcmp(name, "tcp_local_port") == 0) return cml_closure(bi_tcp_local_port, 1, 0, NULL);
    if (strcmp(name, "tcp_accept") == 0) return cml_closure(bi_tcp_accept, 1, 0, NULL);
    if (strcmp(name, "tcp_connect") == 0) return cml_closure(bi_tcp_connect, 2, 0, NULL);
    if (strcmp(name, "sock_send") == 0) return cml_closure(bi_sock_send, 2, 0, NULL);
    if (strcmp(name, "sock_recv") == 0) return cml_closure(bi_sock_recv, 2, 0, NULL);
    if (strcmp(name, "sock_recv_all") == 0) return cml_closure(bi_sock_recv_all, 2, 0, NULL);
    if (strcmp(name, "sock_close") == 0) return cml_closure(bi_sock_close, 1, 0, NULL);
    fprintf(stderr, "runtime error: unknown builtin '%s'\n", name);
    exit(1);
}
