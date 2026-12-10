/* gamegfx_file.h - F4z2 part B: /data/ps5-fg-game-graphics.txt, the Game graphics page's own choices (ps5-fsr4-lite
 * THIET-KE-F4Z2-SERIES-S.md v2 B5, critique L12 / L15, critique 2 n11 / n12). Shared by the payload (seriess.inc reads
 * it at launch), the module (menu.inc reads it at start and writes it when a row changes) and the host test
 * (tests/gamegfx_file_test.c): no process access, C and C++.
 *
 * The keys and values are larp / kittygasm's settings.ini ones, so that file can be pasted as it is: the 40 "manual"
 * rows of seriess_rows.h with one of their choices are taken; anything else is reported and left out, and never stops
 * the rest. Case does not matter; a BOM, '\r', blank lines, lines starting with ';' '#' '[' and a " ;" / " #" comment
 * at the end of a line are skipped; `default` is as if the line were not there; a key given twice: the later line
 * wins. A last line with no '\n' is taken as it is (n12: a file written by hand often ends so; a write cut in the
 * middle of a value can only leave a shorter value, which is still one of the choices or is reported). A file longer
 * than GG_MAX_BYTES is not used at all (the real settings.ini is 18 880 bytes): half a file would silently drop the
 * choices of its second half. */
#pragma once
#include <fcntl.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include "seriess_build.h"

#define GG_MAX_BYTES 32768u
/* F4z3 (THIET-KE-F4Z3 6): the full list. GG_FULL: the 99-row table's keys, the tier A rows offered, the report grouped
 * by reason; GG_UNTESTED (with GG_FULL): the tier B rows too. flags 0: F4z2b's reading and report, byte for byte. */
#define GG_FULL SS_F_FULL
#define GG_UNTESTED SS_F_UNTESTED
#define GG_REPORT_V2 768u   /* the report's size with flags 0 (payload and menu) */
#define GG_REPORT_FULL 2560u /* with GG_FULL */

/* ---- small text helpers (no locale, no allocation) ---- */
static inline int gg_space(char c) {
    return c == ' ' || c == '\t';
}
static inline char gg_low(char c) {
    return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c;
}
/* [a, a + an) equals the NUL-terminated b, case ignored */
static inline int gg_eq(const char *a, size_t an, const char *b) {
    size_t i = 0;
    for (; i < an && b[i]; i++)
        if (gg_low(a[i]) != gg_low(b[i]))
            return 0;
    return i == an && !b[i];
}
/* [a, a + an) equals [b, b + bn), case ignored */
static inline int gg_eqn(const char *a, size_t an, const char *b, size_t bn) {
    if (an != bn)
        return 0;
    for (size_t i = 0; i < an; i++)
        if (gg_low(a[i]) != gg_low(b[i]))
            return 0;
    return 1;
}

/* the next line from *pos: [*b, *e) without its '\n' and a '\r' before it; 0 at the end. The BOM at the file's start
 * is not part of the first line. */
static inline int gg_next_line(const char *buf, size_t n, size_t *pos, const char **b, const char **e) {
    size_t p = *pos;
    if (p == 0 && n >= 3 && (unsigned char)buf[0] == 0xef && (unsigned char)buf[1] == 0xbb &&
        (unsigned char)buf[2] == 0xbf)
        p = 3;
    if (p >= n)
        return 0;
    size_t q = p;
    while (q < n && buf[q] != '\n')
        q++;
    *pos = q < n ? q + 1 : n;
    size_t end = q;
    if (end > p && buf[end - 1] == '\r')
        end--;
    *b = buf + p;
    *e = buf + end;
    return 1;
}

/* one line: 0 = skipped silently (blank, comment, [section]); 1 = key = value ([*kb, *ke), [*vb, *ve), trimmed, the
 * end-of-line comment cut); -1 = not a key = value line */
static inline int gg_split(const char *b, const char *e, const char **kb, const char **ke, const char **vb,
                           const char **ve) {
    while (b < e && gg_space(*b))
        b++;
    while (e > b && gg_space(e[-1]))
        e--;
    if (b == e || *b == ';' || *b == '#' || *b == '[')
        return 0;
    for (const char *p = b + 1; p < e; p++) /* " ;" or " #": a comment to the end of the line */
        if ((*p == ';' || *p == '#') && gg_space(p[-1])) {
            e = p;
            break;
        }
    while (e > b && gg_space(e[-1]))
        e--;
    const char *eq = b;
    while (eq < e && *eq != '=')
        eq++;
    if (eq == e)
        return -1;
    const char *k1 = eq, *v0 = eq + 1;
    while (k1 > b && gg_space(k1[-1]))
        k1--;
    while (v0 < e && gg_space(*v0))
        v0++;
    if (k1 == b)
        return -1;
    *kb = b, *ke = k1, *vb = v0, *ve = e;
    return 1;
}

/* a plain number >= 0 in one form: "1.0" -> "1", ".5" / "0.50" -> "0.5", "007" -> "7"; 0 = not such a number */
static inline int gg_num(const char *s, size_t n, char *out, size_t cap) {
    size_t i = 0, o = 0;
    if (i < n && s[i] == '+')
        i++;
    const size_t i0 = i;
    while (i < n && s[i] == '0')
        i++;
    const size_t ib = i;
    while (i < n && s[i] >= '0' && s[i] <= '9')
        i++;
    const size_t ie = i;
    size_t fb = 0, fe = 0;
    if (i < n && s[i] == '.') {
        fb = ++i;
        while (i < n && s[i] >= '0' && s[i] <= '9')
            i++;
        fe = i;
        while (fe > fb && s[fe - 1] == '0')
            fe--;
    }
    if (i != n || i == i0 || (ie == i0 && fb == 0) || (i == i0 + 1 && s[i0] == '.'))
        return 0;
    if (ie == ib) {
        if (cap < 2)
            return 0;
        out[o++] = '0';
    }
    for (size_t k = ib; k < ie; k++) {
        if (o + 1 >= cap)
            return 0;
        out[o++] = s[k];
    }
    if (fe > fb) {
        if (o + 1 >= cap)
            return 0;
        out[o++] = '.';
        for (size_t k = fb; k < fe; k++) {
            if (o + 1 >= cap)
                return 0;
            out[o++] = s[k];
        }
    }
    out[o] = 0;
    return 1;
}

/* the row of a settings.ini key among the first nrows rows, or NULL (a row with no key is never found) */
static inline const struct ss_row *gg_row_by_key_n(const char *k, size_t kn, int nrows) {
    for (int i = 0; i < nrows; i++)
        if (k_ss_rows[i].key && gg_eq(k, kn, k_ss_rows[i].key))
            return &k_ss_rows[i];
    return 0;
}
static inline const struct ss_row *gg_row_by_key(const char *k, size_t kn) {
    return gg_row_by_key_n(k, kn, SS_NROWS);
}
/* the rows a reading with these flags knows */
static inline int gg_nrows(unsigned flags) {
    return (flags & GG_FULL) ? SS3_NROWS : SS_NROWS;
}
/* a row the menu writes (and an own choice can be) with these flags: manual, its tier switched on */
static inline int gg_row_ours(const struct ss_row *r, unsigned flags) {
    return r && ss_row_offered(r, flags & (GG_FULL | GG_UNTESTED));
}
/* the choice a value is (index in r->choice), -1: none */
static inline int gg_choice(const struct ss_row *r, const char *v, size_t vn) {
    for (int i = 0; i < r->nchoices && i < SS_MAX_CHOICES; i++)
        if (r->choice[i] && gg_eq(v, vn, r->choice[i]))
            return i;
    if (r->type != SS_T_FLOAT && r->type != SS_T_INT)
        return -1;
    char a[24], c[24];
    if (!gg_num(v, vn, a, sizeof(a)))
        return -1;
    for (int i = 0; i < r->nchoices && i < SS_MAX_CHOICES; i++)
        if (r->choice[i] && gg_num(r->choice[i], strlen(r->choice[i]), c, sizeof(c)) && strcmp(a, c) == 0)
            return i;
    return -1;
}
/* the choice text of a row's value (lower case, as the file has it), NULL: the value is none of its choices */
static inline const char *gg_choice_text(const struct ss_row *r, uint32_t value) {
    for (int i = 0; i < r->nchoices && i < SS_MAX_CHOICES; i++)
        if (r->choice[i] && r->choice_val[i] == value)
            return r->choice[i];
    return 0;
}
/* the follow pair (WaterReflectionResX / Y): one row follows the other */
static inline int gg_is_pair(const struct ss_row *r) {
    if (r->after != SS_NO_BIT)
        return 1;
    for (int i = 0; i < SS_NROWS; i++)
        if (k_ss_rows[i].after == r->bit)
            return 1;
    return 0;
}
/* why a row's key cannot be an own choice, NULL: it can (a "manual" row; F4z2b's sentences) */
static inline const char *gg_row_refused(const struct ss_row *r) {
    if (r->manual)
        return 0;
    if (gg_is_pair(r))
        return "only with the Series S preset";
    if ((r->kind >> 1) != SS_OP_NOTE) /* small_cull_threshold: which way is cheaper is not measured on a PS5 (N12) */
        return "not offered yet";
    return "not offered on a PS5";
}
/* F4z3 (6): the same with the flags - flags 0 is gg_row_refused() over the 45 rows */
static inline const char *gg_row_refused_ex(const struct ss_row *r, unsigned flags) {
    if (r->bit >= SS_NROWS && !(flags & GG_FULL))
        return "not offered on a PS5";
    if (r->refuse == SS_REFUSE_FORK)
        return "the fork drives this, use its own menu";
    if (r->refuse == SS_REFUSE_PS5 || !r->manual)
        return gg_row_refused(r);
    if (r->tier == SS_TIER_B && !(flags & GG_UNTESTED))
        return "untested, needs ps5-fg-test-gamegfx-untested";
    return 0;
}

/* a report piece by piece; once one does not fit, "..." and nothing more */
struct gg_out {
    char *s;
    size_t cap, n;
    int full;
};
static inline void gg_put(struct gg_out *o, const char *a, size_t an) {
    if (!o->s || !o->cap || o->full)
        return;
    if (o->n + an + 4 > o->cap) { /* room for "..." and the NUL */
        if (o->n + 4 <= o->cap) {
            memcpy(o->s + o->n, "...", 3);
            o->n += 3;
        }
        o->s[o->n] = 0;
        o->full = 1;
        return;
    }
    memcpy(o->s + o->n, a, an);
    o->n += an;
    o->s[o->n] = 0;
}
static inline void gg_puts(struct gg_out *o, const char *a) {
    gg_put(o, a, strlen(a));
}
/* a piece of the file in the report: at most 48 bytes (the longest key is 41), control bytes as '?' */
static inline void gg_put_text(struct gg_out *o, const char *a, size_t an) {
    char t[52] = "";
    size_t k = 0;
    for (; k < an && k < 48; k++)
        t[k] = (unsigned char)a[k] < 0x20 || (unsigned char)a[k] == 0x7f ? '?' : a[k];
    gg_put(o, t, k);
    if (an > 48)
        gg_puts(o, "...");
}

/* the report's "not used" part with GG_FULL: grouped by reason (C12) */
#define GG_GROUPS 8
struct gg_groups {
    const char *why[GG_GROUPS];
    char text[GG_GROUPS][320];
    struct gg_out o[GG_GROUPS];
    int n[GG_GROUPS], ng;
};
static inline struct gg_out *gg_group(struct gg_groups *g, const char *why) {
    int i = 0;
    while (i < g->ng && strcmp(g->why[i], why) != 0)
        i++;
    if (i == g->ng) {
        if (g->ng == GG_GROUPS)
            i = GG_GROUPS - 1; /* more reasons than groups (none today): the last one takes them */
        else {
            g->why[i] = why, g->text[i][0] = 0, g->n[i] = 0;
            g->o[i] = (struct gg_out){g->text[i], sizeof(g->text[i]), 0, 0};
            g->ng++;
        }
    }
    gg_puts(&g->o[i], g->n[i]++ ? ", " : "");
    return &g->o[i];
}

/* Reads the file's text (n bytes; buf[n] need not be 0). own[]: the choices taken, at most max_own, one per row, in
 * the order first seen. report (may be NULL): one line for the log - "N own choices (key = value, ...); M not used
 * (key = value: why; ...); the later line used for: key, ..." - cut with "..." when long. Returns the number of own
 * choices, or -1 when the file must not be used (longer than GG_MAX_BYTES). flags: GG_FULL / GG_UNTESTED (F4z3); 0 is
 * F4z2b's reading. */
static inline int gg_parse_ex(const char *buf, size_t n, struct ss_own *own, int max_own, char *report,
                              size_t report_sz, unsigned flags) {
    struct gg_out rep = {report, report_sz, 0, 0};
    if (report && report_sz)
        report[0] = 0;
    if (n > GG_MAX_BYTES) {
        char t[96];
        snprintf(t, sizeof(t), "longer than %u KiB - not used, no line taken", GG_MAX_BYTES >> 10);
        gg_puts(&rep, t);
        return -1;
    }
    const int full = (flags & GG_FULL) != 0, nrows = gg_nrows(flags);
    char bad[2048] = "", dup[320] = "";
    struct gg_out ob = {bad, full ? sizeof(bad) : (size_t)640, 0, 0}, od = {dup, sizeof(dup), 0, 0};
    struct gg_groups grp;
    grp.ng = 0;
    int nown = 0, nbad = 0, ndup = 0;
    struct ss_bits dup_said = {{0, 0}};
    size_t pos = 0;
    const char *lb, *le;
    while (gg_next_line(buf, n, &pos, &lb, &le)) {
        const char *kb, *ke, *vb, *ve;
        const int kv = gg_split(lb, le, &kb, &ke, &vb, &ve);
        if (kv == 0)
            continue;
        const char *why = 0;
        const struct ss_row *r = 0;
        if (kv < 0)
            why = "not a key = value line";
        else {
            const size_t vn = (size_t)(ve - vb);
            if (gg_eq(vb, vn, "default")) { /* as if no line: an earlier choice for it is dropped (the later wins) */
                r = gg_row_by_key_n(kb, (size_t)(ke - kb), nrows);
                for (int k = 0; r && r->manual && k < nown; k++)
                    if (own[k].bit == r->bit) {
                        memmove(&own[k], &own[k + 1], (size_t)(nown - k - 1) * sizeof(own[0]));
                        nown--;
                        if (!ss_bit_get(&dup_said, r->bit)) {
                            ss_bit_set(&dup_said, r->bit);
                            gg_puts(&od, ndup++ ? ", " : "");
                            gg_puts(&od, r->key);
                        }
                        break;
                    }
                continue;
            }
            r = gg_row_by_key_n(kb, (size_t)(ke - kb), nrows);
            int c = -1;
            if (!r)
                why = full && gg_eq(kb, (size_t)(ke - kb), "gamma") ? "the game saves this itself"
                                                                     : "not offered on a PS5";
            else if ((why = full ? gg_row_refused_ex(r, flags) : gg_row_refused(r)) == 0 &&
                     (c = gg_choice(r, vb, vn)) < 0)
                why = r->nchoices == 1 ? "only medium is offered (LOW costs more here)" : "not one of its values";
            if (!why) {
                int k = 0;
                while (k < nown && own[k].bit != r->bit)
                    k++;
                if (k < nown) {
                    own[k].value = r->choice_val[c];
                    if (!ss_bit_get(&dup_said, r->bit)) {
                        ss_bit_set(&dup_said, r->bit);
                        gg_puts(&od, ndup++ ? ", " : "");
                        gg_puts(&od, r->key);
                    }
                } else if (nown < max_own && own) {
                    own[nown].bit = r->bit;
                    own[nown].value = r->choice_val[c];
                    nown++;
                } else
                    why = "more own choices than room for them";
            }
        }
        if (why && full) { /* grouped: the key, and its value when the value is what is wrong */
            nbad++;
            struct gg_out *go = gg_group(&grp, why);
            if (kv > 0) {
                gg_put_text(go, kb, (size_t)(ke - kb));
                if (r && !gg_row_refused_ex(r, flags)) {
                    gg_puts(go, " = ");
                    gg_put_text(go, vb, (size_t)(ve - vb));
                }
            } else {
                gg_puts(go, "\"");
                gg_put_text(go, lb, (size_t)(le - lb));
                gg_puts(go, "\"");
            }
        } else if (why) {
            gg_puts(&ob, nbad++ ? "; " : "");
            if (kv > 0) {
                gg_put_text(&ob, kb, (size_t)(ke - kb));
                gg_puts(&ob, " = ");
                gg_put_text(&ob, vb, (size_t)(ve - vb));
            } else {
                gg_puts(&ob, "\"");
                gg_put_text(&ob, lb, (size_t)(le - lb));
                gg_puts(&ob, "\"");
            }
            gg_puts(&ob, ": ");
            gg_puts(&ob, why);
        }
    }
    char t[48];
    snprintf(t, sizeof(t), "%d own choice%s", nown, nown == 1 ? "" : "s");
    gg_puts(&rep, t);
    for (int k = 0; k < nown; k++) {
        const struct ss_row *r = ss_row_by_bit(own[k].bit);
        const char *v = r ? gg_choice_text(r, own[k].value) : 0;
        gg_puts(&rep, k ? ", " : " (");
        gg_puts(&rep, r ? r->key : "?");
        gg_puts(&rep, " = ");
        gg_puts(&rep, v ? v : "?");
    }
    if (nown)
        gg_puts(&rep, ")");
    for (int i = 0; i < grp.ng; i++) {
        gg_puts(&ob, i ? "; " : "");
        gg_puts(&ob, grp.why[i]);
        gg_puts(&ob, ": ");
        gg_puts(&ob, grp.text[i]);
    }
    if (nbad) {
        snprintf(t, sizeof(t), "; %d not used (", nbad);
        gg_puts(&rep, t);
        gg_puts(&rep, bad);
        gg_puts(&rep, ")");
    }
    if (ndup) {
        gg_puts(&rep, "; given twice, the later line used: ");
        gg_puts(&rep, dup);
    }
    return nown;
}
static inline int gg_parse(const char *buf, size_t n, struct ss_own *own, int max_own, char *report,
                           size_t report_sz) {
    return gg_parse_ex(buf, n, own, max_own, report, report_sz, 0);
}

/* the own choices a file holds (settings.inc's report, L14), -1: not used */
static inline int gg_count_own_ex(const char *buf, size_t n, unsigned flags) {
    struct ss_own own[SS3_NROWS];
    return gg_parse_ex(buf, n, own, SS3_NROWS, 0, 0, flags);
}
static inline int gg_count_own(const char *buf, size_t n) {
    return gg_count_own_ex(buf, n, 0);
}

/* The file as the menu writes it: a note, the own choices (the 40 manual keys) in the table's order as "key = value",
 * then, as they were, the old file's valid "key = value" lines of other keys (the last of each key: the one that
 * counts). Comments, sections and lines that are not key = value are not kept. old may be NULL. Returns the length
 * (text NUL-terminated), or -1 when it does not fit in cap or old is longer than GG_MAX_BYTES (not ours to cut).
 * F4z3 (C5): the menu's lines are the rows of the tiers switched on by flags; the lines of a tier switched off are
 * kept as they were, like other keys (switching the full list off and touching a row keeps the tier A choices). */
static inline long gg_write_text_ex(const struct ss_own *own, int nown, const char *old, size_t old_n, char *out,
                                    size_t cap, unsigned flags) {
    struct gg_out o = {out, cap, 0, 0};
    if (!out || !cap || (old && old_n > GG_MAX_BYTES))
        return -1;
    out[0] = 0;
    gg_puts(&o, (flags & GG_FULL)
                    ? "# Game graphics: the in-game menu's own choices (larp / kittygasm settings.ini keys; cheaper only)\n"
                    : "# Game graphics: the in-game menu's own choices (larp / kittygasm settings.ini keys; lower only)\n");
    for (int i = 0; i < gg_nrows(flags); i++) {
        const struct ss_row *r = &k_ss_rows[i];
        for (int k = 0; gg_row_ours(r, flags) && k < nown; k++)
            if (own[k].bit == r->bit) {
                const char *v = gg_choice_text(r, own[k].value);
                if (v) {
                    gg_puts(&o, r->key);
                    gg_puts(&o, " = ");
                    gg_puts(&o, v);
                    gg_puts(&o, "\n");
                }
                break;
            }
    }
    size_t pos = 0;
    const char *lb, *le;
    while (old && gg_next_line(old, old_n, &pos, &lb, &le)) {
        const char *kb, *ke, *vb, *ve;
        if (gg_split(lb, le, &kb, &ke, &vb, &ve) != 1)
            continue;
        const struct ss_row *r = gg_row_by_key_n(kb, (size_t)(ke - kb), SS3_NROWS);
        if (gg_row_ours(r, flags))
            continue;
        int later = 0; /* the same key again further down: that line is the one kept */
        size_t p2 = pos;
        const char *b2, *e2;
        while (!later && gg_next_line(old, old_n, &p2, &b2, &e2)) {
            const char *k2, *k2e, *v2, *v2e;
            later = gg_split(b2, e2, &k2, &k2e, &v2, &v2e) == 1 &&
                    gg_eqn(kb, (size_t)(ke - kb), k2, (size_t)(k2e - k2));
        }
        if (later)
            continue;
        gg_put(&o, lb, (size_t)(le - lb));
        gg_puts(&o, "\n");
    }
    return o.full ? -1 : (long)o.n;
}
static inline long gg_write_text(const struct ss_own *own, int nown, const char *old, size_t old_n, char *out,
                                 size_t cap) {
    return gg_write_text_ex(own, nown, old, old_n, out, cap, 0);
}

/* text -> path: path.tmp, then rename (a reader never sees half a file). Returns 0 written; 1 written in place
 * because the rename failed (the caller logs it: a cut write could then leave half a file); -1 not written. */
static inline int gg_write_file(const char *path, const char *text, size_t n) {
    char tmp[200];
    if ((size_t)snprintf(tmp, sizeof(tmp), "%s.tmp", path) >= sizeof(tmp))
        return -1;
    int done = 0;
    for (int pass = 0; pass < 2 && !done; pass++) {
        const char *to = pass ? path : tmp;
        const int fd = open(to, O_WRONLY | O_CREAT | O_TRUNC, 0666);
        if (fd < 0) {
            if (!pass)
                continue;
            return -1;
        }
        size_t w = 0;
        while (w < n) {
            const ssize_t k = write(fd, text + w, n - w);
            if (k <= 0)
                break;
            w += (size_t)k;
        }
        const int ok = close(fd) == 0 && w == n;
        if (pass)
            return ok ? 1 : -1;
        if (ok && rename(tmp, path) == 0)
            done = 1;
        else
            (void)unlink(tmp);
    }
    return done ? 0 : -1;
}
