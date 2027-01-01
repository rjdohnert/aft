#define _CRT_SECURE_NO_WARNINGS
#include "basic_internal.h"

int basic_is_array(const BasicArrayInfo *arrays, int count,
                          const char *name) {
    char clean[128]; bool str;
    basic_ident(name, clean, sizeof(clean), &str, NULL);
    for (int i = 0; i < count; i++)
        if (_stricmp(arrays[i].name, clean) == 0) return i;
    return -1;
}

void basic_expr(Emitter *e, const char *s, bool condition,
                        const BasicArrayInfo *arrays, int array_count);

void basic_emit_args(Emitter *e, const char *text,
                            const BasicArrayInfo *arrays, int array_count) {
    char copy[768]; basic_copy(copy, sizeof(copy), text);
    char *p = copy; bool quote = false; int depth = 0;
    int total = 0;
    for (char *q = p; ; q++) {
        if (*q == '"') quote = !quote;
        else if (*q == '(') depth++;
        else if (*q == ')') depth--;
        if ((*q == ',' && !quote && depth == 0) || *q == '\0') {
            char saved = *q; *q = '\0'; char *arg = aft_trim(p);
            if (*arg) {
                if (total++) aft_emit_text(e, ", ");
                aft_emit_text(e, "(double)(");
                basic_expr(e, arg, false, arrays, array_count);
                aft_emit_text(e, ")");
            }
            if (!saved) break;
            p = q + 1;
        }
    }
}

void basic_condition(Emitter *e, const char *s,
                            const BasicArrayInfo *arrays, int array_count) {
    bool q=false;int depth=0;
    for(const char*p=s;*p;p++){
        if(*p=='"')q=!q;
        else if(!q&&*p=='(')depth++;
        else if(!q&&*p==')')depth--;
        else if(!q&&depth==0&&_strnicmp(p,"AND",3)==0&&
                (p==s||!isalnum((unsigned char)p[-1]))&&!isalnum((unsigned char)p[3])){
            char left[512],right[512];size_t n=(size_t)(p-s);if(n>=sizeof(left))break;
            memcpy(left,s,n);left[n]='\0';basic_copy(right,sizeof(right),p+3);
            aft_emit_text(e,"(");basic_condition(e,aft_trim(left),arrays,array_count);
            aft_emit_text(e,") && (");basic_condition(e,aft_trim(right),arrays,array_count);
            aft_emit_text(e,")");return;
        }
    }
    q=false;depth=0;
    for(const char*p=s;*p;p++){
        if(*p=='"')q=!q;
        else if(!q&&*p=='(')depth++;
        else if(!q&&*p==')')depth--;
        else if(!q&&depth==0&&_strnicmp(p,"OR",2)==0&&
                (p==s||!isalnum((unsigned char)p[-1]))&&!isalnum((unsigned char)p[2])){
            char left[512],right[512];size_t n=(size_t)(p-s);if(n>=sizeof(left))break;
            memcpy(left,s,n);left[n]='\0';basic_copy(right,sizeof(right),p+2);
            aft_emit_text(e,"(");basic_condition(e,aft_trim(left),arrays,array_count);
            aft_emit_text(e,") || (");basic_condition(e,aft_trim(right),arrays,array_count);
            aft_emit_text(e,")");return;
        }
    }
    bool stringy = strchr(s, '"') != NULL || strchr(s, '$') != NULL;
    if (stringy) {
        const char *ops[] = {"<>", "<=", ">=", "=", "<", ">"};
        for (size_t i = 0; i < sizeof(ops)/sizeof(ops[0]); i++) {
            const char *q = strstr(s, ops[i]);
            if (q) {
                char left[512], right[512];
                size_t n = (size_t)(q - s);
                if (n >= sizeof(left)) return;
                memcpy(left, s, n); left[n] = '\0';
                basic_copy(right, sizeof(right), q + strlen(ops[i]));
                aft_emit_text(e, "aft_basic_strcmp(");
                basic_expr(e, aft_trim(left), false, arrays, array_count);
                aft_emit_text(e, ", ");
                basic_expr(e, aft_trim(right), false, arrays, array_count);
                aft_emit_text(e, ") %s 0", strcmp(ops[i], "=") == 0 ? "==" :
                                           strcmp(ops[i], "<>") == 0 ? "!=" : ops[i]);
                return;
            }
        }
    }
    basic_expr(e, s, true, arrays, array_count);
}

void basic_expr(Emitter *e, const char *s, bool condition,
                        const BasicArrayInfo *arrays, int array_count) {
    bool quote = false;
    int depth = 0;
    for (const char *op = s; *op; op++) {
        if (*op == '"') quote = !quote;
        else if (!quote && *op == '(') depth++;
        else if (!quote && *op == ')') depth--;
        else if (!quote && depth == 0 && *op == '+' &&
                 (strchr(s, '$') || strchr(s, '"'))) {
            char left[512], right[512]; size_t n=(size_t)(op-s);
            if(n>=sizeof(left))break;
            memcpy(left,s,n);left[n]='\0';basic_copy(right,sizeof(right),op+1);
            aft_emit_text(e,"aft_basic_concat(");
            basic_expr(e,aft_trim(left),false,arrays,array_count);
            aft_emit_text(e,",");
            basic_expr(e,aft_trim(right),false,arrays,array_count);
            aft_emit_text(e,")");return;
        }
        else if (!quote && depth == 0 &&
                 (*op == '^' || *op == '\\')) {
            char left[512], right[512];
            size_t n = (size_t)(op - s);
            if (n >= sizeof(left)) break;
            memcpy(left, s, n); left[n] = '\0';
            basic_copy(right, sizeof(right), op + 1);
            aft_emit_text(e, *op == '^' ? "pow(" : "aft_basic_idiv(");
            basic_expr(e, aft_trim(left), condition, arrays, array_count);
            aft_emit_text(e, ",");
            basic_expr(e, aft_trim(right), condition, arrays, array_count);
            aft_emit_text(e, ")");
            return;
        }
    }
    for (const char *p = s; *p; p++) {
        if (*p == '"') {
            aft_emit_text(e, "\"");
            for (p++; *p; p++) {
                if (*p == '"' && p[1] == '"') { aft_emit_text(e, "\\\""); p++; }
                else if (*p == '"') { aft_emit_text(e, "\""); break; }
                else {
                    if (*p == '\\') aft_emit_text(e, "\\\\");
                    else aft_emit_text(e, "%c", *p);
                }
            }
        } else if ((isalpha((unsigned char)*p) || *p == '_')) {
            char ident[256] = {0}; size_t n = 0;
            while (basic_identifier_char(p[n]) && n + 1 < sizeof(ident))
                ident[n] = p[n], n++;
            ident[n] = '\0';
            char upper[128], clean[128]; bool str;
            basic_copy(upper, sizeof(upper), ident);
            for (char *u=upper; *u; u++) *u = (char)toupper((unsigned char)*u);
            basic_ident(ident, clean, sizeof(clean), &str, NULL);
            const char *mapped = NULL;
            struct { const char *from, *to; } names[] = {
                {"AND","&&"},{"OR","||"},{"XOR","^"},{"NOT","!"},
                {"MOD","%"},{"TRUE","1"},{"FALSE","0"},
                {"ABS","fabs"},{"SGN","aft_basic_sgn"},{"SQR","sqrt"},
                {"SIN","sin"},{"COS","cos"},{"TAN","tan"},{"ATN","atan"},
                {"EXP","exp"},{"LOG","log"},{"LOG10","log10"},
                {"INT","floor"},{"FIX","trunc"},{"RND","aft_basic_rnd"},
                {"LEN","aft_basic_len"},{"ASC","aft_basic_asc"},
                {"INSTR","aft_basic_instr"},{"VAL","aft_basic_val"},
                {"LEFT$","aft_basic_left"},{"RIGHT$","aft_basic_right"},
                {"MID$","aft_basic_mid"},{"CHR$","aft_basic_chr"},
                {"STR$","aft_basic_str"},{"SPACE$","aft_basic_space"},
                {"STRING$","aft_basic_string"},{"UCASE$","aft_basic_ucase"},
                {"LCASE$","aft_basic_lcase"},{"LTRIM$","aft_basic_ltrim"},
                {"RTRIM$","aft_basic_rtrim"},{"CINT","aft_basic_cint"},
                {"CLNG","aft_basic_clng"},{"CSNG","(float)"},{"CDBL","(double)"},
                {"ERR","aft_basic_err"},{"ERL","aft_basic_erl"},
                {"ERDEV","aft_basic_erdev"},{"ERDEV$","aft_basic_erdev_s"},
                {"EOF","aft_basic_eof"},{"LOC","aft_basic_loc"},
                {"LOF","aft_basic_lof"},{"FN","aft_def_"}
            };
            for (size_t i=0; i<sizeof(names)/sizeof(names[0]); i++)
                if (strcmp(upper, names[i].from) == 0) { mapped = names[i].to; break; }
            int arr = basic_is_array(arrays, array_count, clean);
            const char *after = p + n;
            while (isspace((unsigned char)*after)) after++;
            if (*after == '(' && strcmp(upper,"CSTR$")==0) {
                const char *close=after+1; int cd=1; bool cq=false;
                for (;*close&&cd;close++) {
                    if(*close=='"')cq=!cq;
                    else if(!cq&&*close=='(')cd++;
                    else if(!cq&&*close==')')cd--;
                }
                if(!cd) {
                    char inside[512]; size_t il=(size_t)(close-after-2);
                    if(il>=sizeof(inside))il=sizeof(inside)-1;
                    memcpy(inside,after+1,il);inside[il]='\0';
                    aft_emit_text(e,"aft_basic_fixed_str(");
                    basic_expr(e,aft_trim(inside),false,arrays,array_count);
                    aft_emit_text(e,",%d)",basic_fixed_decimal_scale(inside));
                    p=close-1;continue;
                }
            }
            if (*after == '.') {
                aft_emit_text(e,"%s",clean);
                const char *walk=after;
                while (*walk=='.') {
                    walk++;
                    const char *ms=walk;
                    while (basic_identifier_char(*walk)) walk++;
                    aft_emit_text(e,".");
                    aft_emit_text(e,"%.*s",(int)(walk-ms),ms);
                    const char *ws=walk; while(isspace((unsigned char)*ws))ws++;
                    if(*ws=='(') {
                        const char *ce=ws+1;int d=1;bool q=false;
                        for(;*ce&&d;ce++){
                            if(*ce=='"')q=!q;
                            else if(!q&&*ce=='(')d++;
                            else if(!q&&*ce==')')d--;
                        }
                        if(d)break;
                        char inside[512];size_t il=(size_t)(ce-ws-2);
                        if(il>=sizeof(inside))il=sizeof(inside)-1;
                        memcpy(inside,ws+1,il);inside[il]='\0';
                        aft_emit_text(e,"[aft_basic_i32(");
                        basic_expr(e,aft_trim(inside),false,arrays,array_count);
                        aft_emit_text(e,")");aft_emit_text(e,"]");
                        walk=ce;
                    }
                    while(isspace((unsigned char)*walk))walk++;
                }
                p=walk-1;
                continue;
            }
            if (!mapped && arr < 0 && *after == '(') {
                BasicProcSignature *proc = basic_find_proc_signature(clean);
                if (proc) {
                    const char *close = after;
                    int call_depth = 0;
                    for (; *close; close++) {
                        if (*close == '(') call_depth++;
                        else if (*close == ')' && --call_depth == 0) break;
                    }
                    if (*close) {
                        char call_text[768];
                        size_t call_len = (size_t)(close - p + 1);
                        if (call_len >= sizeof(call_text)) call_len = sizeof(call_text)-1;
                        memcpy(call_text, p, call_len); call_text[call_len] = '\0';
                        basic_emit_call(e, call_text, arrays, array_count);
                        p = close;
                        continue;
                    }
                }
            }
            if(mapped && *after=='(' &&
               (strcmp(upper,"MID$")==0||strcmp(upper,"INSTR")==0||
                strcmp(upper,"STRING$")==0)) {
                int d=0,commas=0;
                for(const char*q=after+1;*q;q++){
                    if(*q=='(')d++;else if(*q==')'){if(!d)break;d--;}
                    else if(*q==','&&!d)commas++;
                }
                if(strcmp(upper,"MID$")==0&&commas==1)mapped="aft_basic_mid";
                if(strcmp(upper,"MID$")==0&&commas==2)mapped="aft_basic_midn";
                if(strcmp(upper,"INSTR")==0&&commas==2)mapped="aft_basic_instr_at";
                if(strcmp(upper,"STRING$")==0) {
                    const char *second = strchr(after + 1, ',');
                    if(second) {
                        second = aft_trim((char *)second + 1);
                        if(*second == '"' || strchr(second, '$'))
                            mapped = "aft_basic_string_s";
                    }
                }
            }
            if (arr >= 0 && *after == '(') {
                const char *close = strchr(after, ')'); int dimensions = arrays[arr].dims;
                char inside[512] = {0};
                if (!close) { aft_emit_text(e, "0"); p += n-1; continue; }
                size_t ilen = (size_t)(close-after-1);
                if (ilen >= sizeof(inside)) ilen = sizeof(inside)-1;
                memcpy(inside, after+1, ilen);
                aft_emit_text(e, arrays[arr].string
                              ? "aft_basic_array_str(&%s,%d,"
                              : "aft_basic_array_num(&%s,%d,", clean, dimensions);
                basic_emit_args(e, inside, arrays, array_count);
                aft_emit_text(e, ")");
                p = close;
            } else if (mapped) {
                aft_emit_text(e, "%s", mapped);
                p += n-1;
                if (strcmp(mapped, "aft_basic_erdev_s") == 0 && *after != '(')
                    aft_emit_text(e, "()");
                if(strcmp(mapped,"aft_basic_rnd")==0&&*after!='(')
                    aft_emit_text(e,"(1)");
                if (strcmp(mapped, "aft_def_") == 0) {
                    const char *q = p + 1;
                    if (isalpha((unsigned char)*q)) {
                        while (isalnum((unsigned char)*q)) aft_emit_text(e, "%c", *q++);
                        p = q - 1;
                    }
                }
            } else {
                aft_emit_text(e, "%s", clean);
                p += n-1;
            }
        } else if (*p=='@') {
            continue;
        } else if (*p == '@') {
            continue;
        } else if (!condition && *p == '=' &&
                   !(p[1] == '=') && !(p > s && p[-1] == '<')) {
            aft_emit_text(e, "=");
        } else if (*p == '<' && p[1] == '>') { aft_emit_text(e, "!="); p++; }
        else if ((*p == '<' || *p == '>') && p[1] == '=') {
            aft_emit_text(e,"%c=",*p);p++;
        }
        else if (*p == '=' && condition) { aft_emit_text(e, "=="); }
        else aft_emit_text(e, "%c", *p);
    }
}


void basic_emit_lvalue(Emitter *e, const char *lhs,
                              const BasicArrayInfo *arrays, int count) {
    if (strchr(lhs,'.')) {
        basic_expr(e,lhs,false,arrays,count);
        return;
    }
    const char *lp = strchr(lhs, '('), *rp = lp ? strrchr(lp, ')') : NULL;
    if (lp && rp) {
        int dims; const BasicArrayInfo *a = basic_array_find(arrays, count, lhs, &dims);
        char args[512], base[128] = {0};
        size_t len = (size_t)(rp-lp-1);
        if (len >= sizeof(args)) len = sizeof(args)-1;
        memcpy(args, lp+1, len); args[len] = '\0';
        basic_ident((char *)lhs, base, sizeof(base), NULL, NULL);
        {
            char before[128]; size_t bn=(size_t)(lp-lhs);
            if (bn >= sizeof(before)) bn=sizeof(before)-1;
            memcpy(before,lhs,bn); before[bn]='\0';
            basic_ident(before,base,sizeof(base),NULL,NULL);
        }
        if (a)
            aft_emit_text(e, "(%s(&%s,%d,",
                          a->string ? "aft_basic_array_str" : "aft_basic_array_num_ref",
                          base, dims);
        else aft_emit_text(e, "aft_basic_missing");
        basic_emit_args(e, args, arrays, count);
        aft_emit_text(e, "))");
    } else {
        char clean[128]; basic_ident(lhs, clean, sizeof(clean), NULL, NULL);
        aft_emit_text(e, "%s", clean);
    }
}


