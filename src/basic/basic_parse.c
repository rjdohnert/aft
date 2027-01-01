#define _CRT_SECURE_NO_WARNINGS
#include "basic_internal.h"

BasicUdt basic_udts[32];
int basic_udt_count;
char basic_deftype[26];
char basic_active_result[128];
BasicProcInfo basic_procs[128];
int basic_proc_count;
BasicNode *basic_resume_root;
BasicNode *basic_program_root;
int basic_active_do[64], basic_active_do_count;
int basic_active_for[64], basic_active_for_count;
int basic_loop_id;

void basic_free_lines(BasicLine *lines, int count) {
    if (!lines) return;
    for (int i = 0; i < count; i++) free(lines[i].text);
    free(lines);
}

const BasicUdt *basic_udt_find(const char *name) {
    for (int i=0;i<basic_udt_count;i++)
        if (_stricmp(basic_udts[i].name,name)==0) return &basic_udts[i];
    return NULL;
}

int basic_primitive_size(const char *type, int fixed,
                                int seen, size_t *nested) {
    if (seen>32) return 0;
    if (!strcmp(type,"INTEGER")||!strcmp(type,"%")) return 2;
    if (!strcmp(type,"LONG")||!strcmp(type,"&")) return 4;
    if (!strcmp(type,"SINGLE")||!strcmp(type,"!")) return 4;
    if (!strcmp(type,"DOUBLE")||!strcmp(type,"#")) return 8;
    if (!strcmp(type,"CURRENCY")||!strcmp(type,"DECIMAL")) return 8;
    if (!strcmp(type,"STRING")) return fixed?fixed:255;
    const BasicUdt *u=basic_udt_find(type);
    if (!u) return 0;
    if (!u->codec_size) return 0;
    if (nested) *nested=u->codec_size;
    return (int)u->codec_size;
}

bool basic_finalize_udts(char *diag,size_t ds) {
    for (int pass=0;pass<=basic_udt_count;pass++) {
        for (int i=0;i<basic_udt_count;i++) {
            BasicUdt *u=&basic_udts[i]; size_t size=0; bool valid=true;
            for (int f=0;f<u->field_count;f++) {
                BasicUdtField *field=&u->fields[f]; size_t nested=0;
                int width=basic_primitive_size(field->type,field->string_size,
                                               pass,&nested);
                if (!width) { valid=false; break; }
                size_t count=1;
                for (int d=0;d<field->dimensions;d++)
                    count*=(size_t)field->bound[d];
                if (count>(4096-size)/((size_t)width)) {
                    snprintf(diag,ds,"Line %d: TYPE '%s' exceeds 4096-byte record codec",
                             u->line,u->name); return false;
                }
                size+=(size_t)width*count;
            }
            if (valid && u->codec_size==0) u->codec_size=size;
        }
    }
    for (int i=0;i<basic_udt_count;i++)
        if (!basic_udts[i].codec_size) {
            snprintf(diag,ds,"Line %d: TYPE '%s' has an unknown/cyclic field ABI",
                     basic_udts[i].line,basic_udts[i].name); return false;
        }
    return true;
}

void basic_type_key(const char *in, char *out, size_t n) {
    basic_copy(out,n,aft_trim((char *)in));
    for (char *p=out; *p; p++) *p=(char)toupper((unsigned char)*p);
}

bool basic_collect_udts(BasicLine *lines, int count,
                               char *diag, size_t ds) {
    basic_udt_count=0;
    for (int i=0;i<count;i++) {
        char *s=aft_trim(lines[i].text);
        if (!basic_kw(s,"TYPE")) continue;
        char header[256]; basic_copy(header,sizeof(header),aft_trim(s+4));
        char *space=strpbrk(header," \t");
        if (space) {
            *space='\0';
            snprintf(diag,ds,
                     "Line %d: TYPE packing/alignment ABI '%s' is unsupported; no vendor alignment is substituted",
                     lines[i].source_line,aft_trim(space+1));
            return false;
        }
        if (!*header || basic_udt_count>=32) {
            snprintf(diag,ds,"Line %d: invalid or excessive TYPE declaration",
                     lines[i].source_line); return false;
        }
        if (basic_udt_find(header)) {
            snprintf(diag,ds,"Line %d: duplicate TYPE '%s'",
                     lines[i].source_line,header); return false;
        }
        BasicUdt *u=&basic_udts[basic_udt_count++];
        memset(u,0,sizeof(*u)); basic_type_key(header,u->name,sizeof(u->name));
        u->line=lines[i].source_line;
        free(lines[i].text); lines[i].text=aft_strdup("");
        bool closed=false;
        for (++i;i<count;i++) {
            char *field=aft_trim(lines[i].text);
            if (_stricmp(field,"END TYPE")==0) {
                free(lines[i].text); lines[i].text=aft_strdup("");
                closed=true; break;
            }
            if (!*field) continue;
            char *as=(char*)basic_find_kw(field,"AS");
            if (!as || as==field || u->field_count>=32) {
                snprintf(diag,ds,"Line %d: TYPE '%s' requires 'name AS type'",
                         lines[i].source_line,u->name); return false;
            }
            *as='\0';
            BasicUdtField *f=&u->fields[u->field_count++];
            char declaration[128]; basic_copy(declaration,sizeof(declaration),aft_trim(field));
            char *op=strchr(declaration,'('),*cl=op?strrchr(op,')'):NULL;
            if (op && cl) {
                *op='\0'; f->dimensions=1; *cl='\0';
                char dims[128][512]; int dc=0;
                if (!basic_split_top_level(op+1,dims,&dc,8) || dc>8) {
                    snprintf(diag,ds,"Line %d: invalid UDT array field dimensions",
                             lines[i].source_line); return false;
                }
                f->dimensions=dc;
                for (int d=0;d<dc;d++) {
                    f->bound[d]=atoi(dims[d])+1;
                    if (f->bound[d]<1) {
                        snprintf(diag,ds,"Line %d: UDT array field bound is not constant",
                                 lines[i].source_line); return false;
                    }
                }
            }
            basic_type_key(declaration,f->name,sizeof(f->name));
            char type[128]; basic_copy(type,sizeof(type),aft_trim(as+2));
            char *star=(char*)basic_find_kw(type,"STRING");
            if (star && _strnicmp(star,"STRING",6)==0) {
                char *mul=strchr(star+6,'*');
                if (!mul) f->string_size=255;
                else f->string_size=atoi(aft_trim(mul+1));
                if (f->string_size<1||f->string_size>255) {
                    snprintf(diag,ds,"Line %d: fixed STRING size must be 1..255",
                             lines[i].source_line); return false;
                }
                basic_copy(f->type,sizeof(f->type),"STRING");
            } else if (basic_kw(type,"DECIMAL") || basic_kw(type,"CURRENCY")) {
                int scale=basic_kw(type,"CURRENCY")?4:0;
                char *comma=basic_kw(type,"DECIMAL")?strchr(type,','):NULL;
                if (comma) scale=atoi(comma+1);
                if (scale<0||scale>8) {
                    snprintf(diag,ds,"Line %d: decimal scale must be 0..8",
                             lines[i].source_line); return false;
                }
                f->decimal_scale=scale;
                basic_copy(f->type,sizeof(f->type),
                           basic_kw(type,"CURRENCY")?"CURRENCY":"DECIMAL");
            } else basic_type_key(type,f->type,sizeof(f->type));
            free(lines[i].text); lines[i].text=aft_strdup("");
        }
        if (!closed) {
            snprintf(diag,ds,"Line %d: TYPE '%s' is missing END TYPE",
                     u->line,u->name); return false;
        }
    }
    return true;
}

const BasicUdt *basic_variable_udt_name(const char *name, BasicNode *root) {
    char clean[128]; basic_ident(name,clean,sizeof(clean),NULL,NULL);
    for (BasicNode *n=root;n;n=n->next) {
        if (n->kind==BK_DIM) {
            char copy[768];basic_copy(copy,sizeof(copy),n->a);
            char parts[32][512];int pc=0;
            if(basic_split_top_level(copy,parts,&pc,32))
                for(int i=0;i<pc;i++){
                    char temp[512];basic_copy(temp,sizeof(temp),parts[i]);
                    char *as=(char*)basic_find_kw(temp,"AS");
                    if(as){
                        *as='\0';char var[128];basic_ident(temp,var,sizeof(var),NULL,NULL);
                        if(_stricmp(var,clean)==0){
                            char type[128];basic_type_key(aft_trim(as+2),type,sizeof(type));
                            return basic_udt_find(type);
                        }
                    }
                }
        }
        const BasicUdt *nested=basic_variable_udt_name(name,n->body);
        if(nested)return nested;
        nested=basic_variable_udt_name(name,n->otherwise);
        if(nested)return nested;
        if(n->kind==BK_SUB||n->kind==BK_FUNCTION){
            BasicProcSignature sig;
            if(basic_parse_proc_signature(n,&sig))
                for(int i=0;i<sig.param_count;i++){
                    char param[128];basic_ident(sig.params[i],param,sizeof(param),NULL,NULL);
                    if(_stricmp(param,clean)==0)return basic_udt_find(sig.param_types[i]);
                }
        }
    }
    return NULL;
}

bool basic_is_typed_dim(const char *name,BasicNode *root) {
    char clean[128];basic_ident(name,clean,sizeof(clean),NULL,NULL);
    for(BasicNode*n=root;n;n=n->next){
        if(n->kind==BK_DIM&&basic_find_kw(n->a,"AS")){
            char copy[768];basic_copy(copy,sizeof(copy),n->a);
            char parts[32][512];int pc=0;
            if(basic_split_top_level(copy,parts,&pc,32))
                for(int i=0;i<pc;i++){
                    char temp[512];basic_copy(temp,sizeof(temp),parts[i]);
                    char *as=(char*)basic_find_kw(temp,"AS");if(as)*as='\0';
                    char var[128];basic_ident(temp,var,sizeof(var),NULL,NULL);
                    if(_stricmp(var,clean)==0)return true;
                }
        }
        if(basic_is_typed_dim(name,n->body)||basic_is_typed_dim(name,n->otherwise))
            return true;
    }
    return false;
}

int basic_fixed_decimal_scale(const char *lvalue) {
    char copy[256]; basic_copy(copy,sizeof(copy),lvalue);
    char *dot=strrchr(copy,'.');
    char base[128]; basic_copy(base,sizeof(base),dot?aft_trim(dot+1):aft_trim(copy));
    for (int i=0;i<basic_udt_count;i++)
        for (int j=0;j<basic_udts[i].field_count;j++)
            if (_stricmp(base,basic_udts[i].fields[j].name)==0)
                return basic_udts[i].fields[j].decimal_scale;
    char variable[128]; basic_ident_lvalue(lvalue,variable,sizeof(variable),NULL,NULL);
    for (BasicNode *n=basic_program_root;n;n=n->next) {
        if(n->kind==BK_DIM) {
            char dim[768];basic_copy(dim,sizeof(dim),n->a);
            char *as=(char*)basic_find_kw(dim,"AS");
            if(as) {
                *as='\0';char clean[128];basic_ident(dim,clean,sizeof(clean),NULL,NULL);
                if(_stricmp(clean,variable)==0)
                    return basic_kw(aft_trim(as+2),"CURRENCY")?4:
                           (strchr(as+2,',')?atoi(strchr(as+2,',')+1):0);
            }
        }
    }
    return 0;
}

int basic_fixed_string_size(const char *lvalue) {
    char copy[256]; basic_copy(copy,sizeof(copy),lvalue);
    char *dot=strrchr(copy,'.');
    char base[128]; basic_copy(base,sizeof(base),dot?aft_trim(dot+1):aft_trim(copy));
    for (int i=0;i<basic_udt_count;i++)
        for (int j=0;j<basic_udts[i].field_count;j++)
            if (_stricmp(base,basic_udts[i].fields[j].name)==0 &&
                _stricmp(basic_udts[i].fields[j].type,"STRING")==0)
                return basic_udts[i].fields[j].string_size;
    char variable[128]; basic_ident_lvalue(lvalue,variable,sizeof(variable),NULL,NULL);
    for (BasicNode *n=basic_program_root;n;n=n->next) {
        if(n->kind==BK_DIM) {
            char dim[768];basic_copy(dim,sizeof(dim),n->a);
            char *as=(char*)basic_find_kw(dim,"AS");
            if(as) {
                *as='\0';char clean[128];basic_ident(dim,clean,sizeof(clean),NULL,NULL);
                char *star=strchr(as+2,'*');
                if(_stricmp(clean,variable)==0 && basic_kw(aft_trim(as+2),"STRING") && star)
                    return atoi(aft_trim(star+1));
            }
        }
    }
    return 0;
}
BasicNode *bn_new(BasicKind kind, int line, int label) {
    BasicNode *n = (BasicNode *)calloc(1, sizeof(*n));
    if (n) { n->kind = kind; n->line = line; n->label = label; }
    return n;
}

void bn_free(BasicNode *n) {
    while (n) {
        BasicNode *next = n->next;
        bn_free(n->body);
        bn_free(n->otherwise);
        free(n);
        n = next;
    }
}

bool basic_kw(const char *s, const char *kw) {
    size_t n = strlen(kw);
    return _strnicmp(s, kw, n) == 0 &&
           (s[n] == '\0' || isspace((unsigned char)s[n]));
}

const char *basic_find_kw(const char *s, const char *kw) {
    bool quoted = false;
    size_t n = strlen(kw);
    const char *start = s;
    for (; *s; s++) {
        if (*s == '"') {
            if (quoted && s[1] == '"') { s++; continue; }
            quoted = !quoted;
        } else if (!quoted && _strnicmp(s, kw, n) == 0 &&
                   (s == start || !isalnum((unsigned char)s[-1])) &&
                   (s[n] == '\0' || !isalnum((unsigned char)s[n]))) {
            return s;
        }
    }
    return NULL;
}

void basic_copy(char *dst, size_t n, const char *src) {
    if (!n) return;
    size_t len = src ? strlen(src) : 0;
    if (len >= n) len = n - 1;
    if (len) memcpy(dst, src, len);
    dst[len] = '\0';
}

bool basic_identifier_char(char c) {
    return isalnum((unsigned char)c) || c == '_' || c == '$' ||
           c == '%' || c == '&' || c == '!' || c == '#';
}

void basic_ident(const char *in, char *out, size_t out_size,
                        bool *string, char *numeric_type) {
    size_t j = 0;
    bool is_string = false;
    char type = 0;
    for (const char *p = in; *p && j + 8 < out_size; p++) {
        unsigned char c = (unsigned char)*p;
        if (isspace(c)) continue;
        if (isalnum(c) || *p == '_') out[j++] = *p;
        else if (*p == '$') is_string = true;
        else if (*p == '%' || *p == '&' || *p == '!' || *p == '#')
            type = *p;
        else if (*p == '.') out[j++] = '_';
    }
    out[j] = '\0';
    if (!j) basic_copy(out, out_size, "aft_anon");
    if (!is_string && !type && isalpha((unsigned char)out[0])) {
        char dt = basic_deftype[toupper((unsigned char)out[0]) - 'A'];
        if (dt == '$') is_string = true;
        else if (dt) type = dt;
    }
    if (is_string) {
        basic_copy(out + j, out_size - j, "_str");
    } else if (type) {
        const char *suffix = type == '%' ? "_i16" : type == '&' ? "_i32" :
                             type == '!' ? "_sng" : "_dbl";
        basic_copy(out + j, out_size - j, suffix);
    }
    if (string) *string = is_string;
    if (numeric_type) *numeric_type = type ? type : '#';
}

void basic_ident_lvalue(const char *in, char *out, size_t out_size,
                               bool *string, char *numeric_type) {
    char base[256];
    basic_copy(base, sizeof(base), in);
    char *open = strchr(base, '(');
    if (open) *open = '\0';
    basic_ident(aft_trim(base), out, out_size, string, numeric_type);
}

bool basic_var_list_contains(const BasicVarInfo *vars, int count,
                                    const char *name) {
    char clean[128]; basic_ident(name, clean, sizeof(clean), NULL, NULL);
    for (int i = 0; i < count; i++)
        if (_stricmp(vars[i].name, clean) == 0) return true;
    return false;
}

bool basic_split_lines(const char *source, BasicLine *lines,
                              int *count, char **storage,
                              char *diagnostic, size_t diagnostic_size) {
    char *copy = aft_strdup(source);
    if (!copy) {
        basic_copy(diagnostic, diagnostic_size, "Out of memory reading BASIC");
        return false;
    }
    *storage = copy;
    char logical[4096] = {0};
    size_t logical_len = 0;
    int logical_source = 1;
    char *cursor = copy;
    int source_line = 1;
    while (*cursor && *count < 5000) {
        char *end = strchr(cursor, '\n');
        if (end) *end = '\0';
        if ((end || *cursor) && strlen(cursor) && cursor[strlen(cursor)-1] == '\r')
            cursor[strlen(cursor)-1] = '\0';
        char *clean = aft_trim(cursor);
        if (!logical_len) logical_source = source_line;
        bool continued = strlen(clean) && clean[strlen(clean)-1] == '_';
        bool trimmed_cont = continued;
        while (trimmed_cont && strlen(clean) &&
               (clean[strlen(clean)-1] == ' ' || clean[strlen(clean)-1] == '\t'))
            clean[strlen(clean)-1] = '\0';
        if (continued) clean[strlen(clean)-1] = '\0';
        if (logical_len + strlen(clean) + 2 < sizeof(logical)) {
            memcpy(logical + logical_len, clean, strlen(clean));
            logical_len += strlen(clean);
            logical[logical_len++] = continued ? ' ' : '\0';
            if (continued) {
                logical[logical_len] = '\0';
            }
        } else {
            snprintf(diagnostic, diagnostic_size,
                     "Line %d: logical BASIC line exceeds 4095 bytes",
                     logical_source);
            return false;
        }
        if (!continued) {
            char *text = aft_trim(logical);
            if (*text) {
                int label = 0;
                if (isdigit((unsigned char)*text)) {
                    char *num_end = NULL;
                    long v = strtol(text, &num_end, 10);
                    if (num_end != text &&
                        (*num_end == '\0' ||
                         isspace((unsigned char)*num_end))) {
                        label = (int)v;
                        text = aft_trim(num_end);
                    }
                }
                bool quote = false, first = true;
                char *stmt = text;
                for (char *p = text; ; p++) {
                    if (*p == '"') {
                        if (quote && p[1] == '"') { p++; continue; }
                        quote = !quote;
                    } else if (!quote && *p == '\'' ) {
                        *p = '\0';
                    }
                    if ((*p == ':' && !quote) || *p == '\0') {
                        char saved = *p; *p = '\0';
                        char *s = aft_trim(stmt);
                        if (*s && *count < 5000) {
                            if (basic_kw(s, "NEXT") && strchr(s + 4, ',')) {
                                char names[768]; basic_copy(names, sizeof(names), aft_trim(s + 4));
                                char *part = names;
                                int expanded = 0;
                                for (char *q = names; ; q++) {
                                    if (*q == ',' || !*q) {
                                        char saved = *q; *q = '\0';
                                        char next_stmt[256];
                                        snprintf(next_stmt, sizeof(next_stmt), "NEXT %s", aft_trim(part));
                                        lines[*count].text = aft_strdup(next_stmt);
                                        if (!lines[*count].text) {
                                            basic_copy(diagnostic, diagnostic_size,
                                                       "Out of memory splitting multi-NEXT");
                                            free(copy); *storage = NULL; return false;
                                        }
                                        lines[*count].source_line = logical_source;
                                        lines[*count].label = first && !expanded ? label : 0;
                                        (*count)++; expanded++;
                                        if (!saved) break;
                                        part = q + 1;
                                    }
                                }
                                first = false;
                            } else {
                                lines[*count].text = aft_strdup(s);
                                if (!lines[*count].text) {
                                    snprintf(diagnostic, diagnostic_size,
                                             "Out of memory splitting BASIC");
                                    free(copy);
                                    *storage = NULL;
                                    return false;
                                }
                                lines[*count].source_line = logical_source;
                                lines[*count].label = first ? label : 0;
                                (*count)++;
                                first = false;
                            }
                        }
                        if (!saved) break;
                        stmt = p + 1;
                    }
                }
            }
            logical_len = 0;
            logical[0] = '\0';
        }
        if (!end) break;
        cursor = end + 1;
        source_line++;
    }
    if (logical_len) {
        snprintf(diagnostic, diagnostic_size,
                 "Line %d: continuation marker has no following line",
                 logical_source);
        free(copy);
        *storage = NULL;
        return false;
    }
    return true;
}

BasicNode *basic_parse_one(BasicLine *line, char *diag, size_t ds);

bool basic_is_closer(const char *s, const char *word) {
    if (_stricmp(s, word) == 0) return true;
    size_t n = strlen(word);
    return _strnicmp(s, word, n) == 0 && isspace((unsigned char)s[n]);
}

BasicNode *basic_parse_list(BasicLine *lines, int count, int *at,
                                    const char *close1, const char *close2,
                                    BasicNode **closing, char *diag, size_t ds) {
    BasicNode *head = NULL, **tail = &head;
    while (*at < count) {
        char *s = lines[*at].text;
        if ((close1 && basic_is_closer(s, close1)) ||
            (close2 && basic_is_closer(s, close2))) {
            if (closing) *closing = basic_parse_one(&lines[*at], diag, ds);
            (*at)++;
            return head;
        }
        BasicNode *n = basic_parse_one(&lines[*at], diag, ds);
        if (diag[0]) return head;
        int this_at = (*at)++;
        if (!n) continue;
        *tail = n; tail = &n->next;
        if (n->kind == BK_SELECT) {
            BasicNode **case_tail = &n->body;
            char next_case[768] = {0};
            int next_case_line = 0, next_case_label = 0;
            bool ended = false;
            while (*at < count) {
                char *item = aft_trim(next_case[0] ? next_case : lines[*at].text);
                if (!basic_kw(item, "CASE") && !basic_is_closer(item, "CASE")) {
                    snprintf(diag, ds, "Line %d: SELECT CASE expects CASE or END SELECT",
                             next_case_line ? next_case_line : lines[*at].source_line);
                    return head;
                }
                int arm_line = next_case_line ? next_case_line : lines[*at].source_line;
                int arm_label = next_case_label ? next_case_label : lines[*at].label;
                BasicNode *arm = bn_new(BK_CASE, arm_line, arm_label);
                if (!arm) {
                    basic_copy(diag, ds, "Out of memory parsing SELECT CASE");
                    return head;
                }
                basic_copy(arm->a, sizeof(arm->a), aft_trim(item + 4));
                *case_tail = arm;
                case_tail = &arm->next;
                next_case[0] = '\0';
                next_case_line = next_case_label = 0;
                if (*at < count && basic_is_closer(lines[*at].text, "CASE"))
                    (*at)++;
                BasicNode *close = NULL;
                arm->body = basic_parse_list(lines, count, at, "CASE", "END SELECT",
                                             &close, diag, ds);
                if (diag[0]) return head;
                if (!close) break;
                bool ends_select = _stricmp(aft_trim(close->a), "END SELECT") == 0;
                if (!ends_select) {
                    basic_copy(next_case, sizeof(next_case), close->a);
                    next_case_line = close->line;
                    next_case_label = close->label;
                }
                bn_free(close);
                if (ends_select) { ended = true; break; }
            }
            if (!ended && diag[0] == '\0') {
                snprintf(diag, ds, "Line %d: missing END SELECT", n->line);
                return head;
            }
            continue;
        }
        if (n->kind == BK_IF && basic_is_closer(lines[this_at].text, "IF") &&
            (!strstr(lines[this_at].text, " THEN ") ||
             strlen(aft_trim(strstr(lines[this_at].text, " THEN ") + 6)) == 0)) {
            BasicNode *between = NULL;
            n->body = basic_parse_list(lines, count, at, "ELSE", "END IF",
                                       &between, diag, ds);
            if (diag[0]) return head;
            if (between && basic_is_closer(between->a, "ELSE")) {
                n->otherwise = basic_parse_list(lines, count, at, "END IF",
                                                NULL, NULL, diag, ds);
                bn_free(between);
            }
            if (diag[0]) return head;
        } else if (n->kind == BK_FOR) {
            BasicNode *next_close = NULL;
            n->body = basic_parse_list(lines, count, at, "NEXT", NULL, &next_close,
                                       diag, ds);
            if (next_close) {
                char *name = aft_trim(next_close->a + 4);
                char expected[128], actual[128];
                basic_ident(n->a, expected, sizeof(expected), NULL, NULL);
                basic_ident(name, actual, sizeof(actual), NULL, NULL);
                if (*name && _stricmp(expected, actual) != 0) {
                    snprintf(diag, ds,
                             "Line %d: NEXT '%s' does not match FOR '%s'",
                             next_close->line, name, n->a);
                    bn_free(next_close);
                    return head;
                }
                bn_free(next_close);
            }
        } else if (n->kind == BK_WHILE) {
            n->body = basic_parse_list(lines, count, at, "WEND", NULL, NULL,
                                       diag, ds);
        } else if (n->kind == BK_DO && n->a[0] == '\0') {
            BasicNode *close = NULL;
            n->body = basic_parse_list(lines, count, at, "LOOP", NULL, &close,
                                       diag, ds);
            if (close) { basic_copy(n->c, sizeof(n->c), aft_trim(close->a + 4)); bn_free(close); }
        } else if (n->kind == BK_SUB || n->kind == BK_FUNCTION) {
            n->body = basic_parse_list(lines, count, at,
                                       n->kind == BK_SUB ? "END SUB" : "END FUNCTION",
                                       NULL, NULL, diag, ds);
        }
        if (diag[0]) return head;
    }
    if (close1 || close2)
        snprintf(diag, ds, "Line %d: missing %s", lines[count ? count-1 : 0].source_line,
                 close1 ? close1 : close2);
    return head;
}

BasicNode *basic_parse_one(BasicLine *line, char *diag, size_t ds) {
    char *s = aft_trim(line->text);
    if (!*s || basic_kw(s, "REM") || *s == '\'') return NULL;
    BasicNode *n = NULL;
    char *p;
    if (_stricmp(s, "ELSE") == 0 || _stricmp(s, "END IF") == 0 ||
        basic_is_closer(s, "CASE") ||
        _stricmp(s, "END SELECT") == 0 ||
        basic_is_closer(s, "NEXT") || basic_is_closer(s, "WEND") ||
        basic_is_closer(s, "LOOP") || _stricmp(s, "END SUB") == 0 ||
        _stricmp(s, "END FUNCTION") == 0) {
        n = bn_new(BK_RAW, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), s);
        return n;
    }
    if (basic_kw(s, "REM")) return NULL;
    if (*s == '#') {
        if (basic_kw(s, "#LANG")) {
            char lang[32];
            basic_copy(lang, sizeof(lang), aft_trim(s + 5));
            if ((_stricmp(lang, "\"QB\"") == 0) ||
                (_stricmp(lang, "\"FB\"") == 0) ||
                (_stricmp(lang, "\"QBX\"") == 0)) return NULL;
            snprintf(diag, ds,
                     "Line %d: #LANG '%s' is not in the portable QB/QBX/FB profile",
                     line->source_line, lang);
        } else {
            snprintf(diag, ds,
                     "Line %d: unsupported BASIC compiler directive '%s'; manual conversion required",
                     line->source_line, s);
        }
        return NULL;
    }
    if (*s == '$') {
        if (basic_kw(s, "$STATIC"))
            return NULL;
        snprintf(diag, ds,
                 "Line %d: unsupported BASIC metacommand '%s'; manual conversion required",
                 line->source_line, s);
        return NULL;
    }
    if (basic_kw(s, "LET")) s = aft_trim(s + 4);
    if (basic_kw(s, "STATIC") || basic_kw(s, "LOCAL") ||
        basic_kw(s, "SHARED")) {
        n = bn_new(BK_RAW, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), s);
        return n;
    }
    if (basic_kw(s, "DECLARE")) {
        n = bn_new(BK_RAW, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), s);
        return n;
    }
    if (basic_kw(s, "OPTION")) {
        n = bn_new(BK_OPTION, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 6)); return n;
    }
    if (basic_kw(s, "SELECT")) {
        char rest[768]; basic_copy(rest, sizeof(rest), aft_trim(s + 6));
        if (basic_kw(rest, "CASE")) {
            basic_copy(rest, sizeof(rest), aft_trim(rest + 4));
        } else {
            snprintf(diag, ds, "Line %d: SELECT requires CASE selector", line->source_line);
            return NULL;
        }
        n = bn_new(BK_SELECT, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), rest);
        return n;
    }
    if (basic_kw(s, "DIM")) {
        n = bn_new(BK_DIM, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 4)); return n;
    }
    if (basic_kw(s, "REDIM")) {
        n = bn_new(BK_REDIM, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 5));
        return n;
    }
    if (basic_kw(s, "DATA")) {
        n = bn_new(BK_DATA, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 4)); return n;
    }
    if (basic_kw(s, "READ")) {
        n = bn_new(BK_READ, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 4)); return n;
    }
    if (basic_kw(s, "RESTORE")) {
        n = bn_new(BK_RESTORE, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 7)); return n;
    }
    if (basic_kw(s, "DEF")) {
        n = bn_new(BK_DEF, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 3)); return n;
    }
    if (basic_kw(s, "SUB")) {
        n = bn_new(BK_SUB, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 3)); return n;
    }
    if (basic_kw(s, "FUNCTION")) {
        n = bn_new(BK_FUNCTION, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 8)); return n;
    }
    if (basic_kw(s, "CALL")) {
        n = bn_new(BK_CALL, line->source_line, line->label);
        char call_text[768]; basic_copy(call_text, sizeof(call_text), aft_trim(s + 4));
        if (!strchr(call_text, '(')) {
            char *space = strpbrk(call_text, " \t");
            if (space) {
                *space = '\0';
                char normalized[1600];
                snprintf(normalized, sizeof(normalized), "%.765s(%.765s)",
                         call_text, aft_trim(space + 1));
                basic_copy(n->a, sizeof(n->a), normalized);
            } else snprintf(n->a, sizeof(n->a), "%.765s()", call_text);
        } else basic_copy(n->a, sizeof(n->a), call_text);
        return n;
    }
    if (basic_kw(s, "PRINT #") || basic_kw(s, "PRINT")) {
        n = bn_new(BK_PRINT, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 5));
        return n;
    }
    if (basic_kw(s, "WRITE")) {
        n = bn_new(BK_PRINT, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 5));
        basic_copy(n->c, sizeof(n->c), "WRITE");
        return n;
    }
    if (basic_kw(s, "LINE INPUT")) {
        n = bn_new(BK_INPUT, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 10));
        basic_copy(n->b, sizeof(n->b), "line"); return n;
    }
    if (basic_kw(s, "INPUT")) {
        n = bn_new(BK_INPUT, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 5)); return n;
    }
    if (basic_kw(s, "IF")) {
        const char *then = basic_find_kw(s + 2, "THEN");
        if (!then) {
            snprintf(diag, ds, "Line %d: IF requires THEN", line->source_line);
            return NULL;
        }
        n = bn_new(BK_IF, line->source_line, line->label);
        size_t len = (size_t)(then - (s + 2));
        if (len >= sizeof(n->a)) len = sizeof(n->a)-1;
        memcpy(n->a, s + 2, len); n->a[len] = '\0';
        aft_trim(n->a);
        const char *action = aft_trim((char *)then + 4);
        if (*action) {
            char action_text[768];
            basic_copy(action_text, sizeof(action_text), action);
            const char *els = basic_find_kw(action_text, "ELSE");
            if (els) *(char *)els = '\0';
            BasicLine in = {aft_trim(action_text), line->source_line, 0};
            n->body = basic_parse_one(&in, diag, ds);
            if (!n->body && diag[0]) { free(n); return NULL; }
            if (isdigit((unsigned char)*aft_trim(action_text))) {
                BasicNode *g = bn_new(BK_GOTO, line->source_line, 0);
                basic_copy(g->a, sizeof(g->a), aft_trim(action_text));
                bn_free(n->body); n->body = g;
            }
            if (els) {
                char saved[768]; basic_copy(saved, sizeof(saved), els + 4);
                BasicLine ei = {saved, line->source_line, 0};
                n->otherwise = basic_parse_one(&ei, diag, ds);
                if (!n->otherwise && diag[0]) { free(n); return NULL; }
            }
        }
        return n;
    }
    if (basic_kw(s, "FOR")) {
        char *eq = strchr(s + 3, '='), *to = (char *)basic_find_kw(s + 3, "TO");
        if (!eq || !to) {
            snprintf(diag, ds, "Line %d: FOR requires '= start TO limit'",
                     line->source_line); return NULL;
        }
        n = bn_new(BK_FOR, line->source_line, line->label);
        *eq = '\0'; *to = '\0';
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 3));
        basic_copy(n->b, sizeof(n->b), aft_trim(eq + 1));
        char *lim = aft_trim(to + 2), *step = (char *)basic_find_kw(lim, "STEP");
        if (step) { *step = '\0'; basic_copy(n->d, sizeof(n->d), aft_trim(step+4)); }
        basic_copy(n->c, sizeof(n->c), lim);
        return n;
    }
    if (basic_kw(s, "WHILE")) {
        n = bn_new(BK_WHILE, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 5)); return n;
    }
    if (_stricmp(s, "DO") == 0 || basic_kw(s, "DO")) {
        n = bn_new(BK_DO, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 2));
        if (n->a[0]) n->b[0] = 1;
        return n;
    }
    if (basic_kw(s, "EXIT DO") || _stricmp(s, "EXIT DO") == 0 ||
        basic_kw(s, "EXIT FOR") || _stricmp(s, "EXIT FOR") == 0) {
        n = bn_new(BK_EXIT, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 5)); return n;
    }
    if (basic_kw(s, "EXIT")) {
        n = bn_new(BK_EXIT, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 4)); return n;
    }
    if (basic_kw(s, "GOSUB")) {
        n = bn_new(BK_GOSUB, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 5)); return n;
    }
    if (basic_kw(s, "GOTO") || basic_kw(s, "GO TO")) {
        n = bn_new(BK_GOTO, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a),
                   aft_trim(s + (basic_kw(s, "GO TO") ? 5 : 4))); return n;
    }
    if (_stricmp(s, "RETURN") == 0) return bn_new(BK_RETURN, line->source_line, line->label);
    if (basic_kw(s, "ON ERROR")) {
        n = bn_new(BK_ERROR, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 8)); return n;
    }
    if (basic_kw(s, "ON")) {
        n = bn_new(BK_ON, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 2)); return n;
    }
    if (basic_kw(s, "RESUME")) {
        n = bn_new(BK_RESUME, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 6)); return n;
    }
    if (basic_kw(s, "SWAP")) {
        n = bn_new(BK_SWAP, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 4)); return n;
    }
    if (basic_kw(s, "ERASE")) {
        n = bn_new(BK_ERASE, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 5)); return n;
    }
    if (basic_kw(s, "OPEN")) {
        n = bn_new(BK_OPEN, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 4)); return n;
    }
    if (basic_kw(s, "CLOSE")) {
        n = bn_new(BK_CLOSE, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 5)); return n;
    }
    if (basic_kw(s, "SEEK")) {
        n = bn_new(BK_SEEK, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 4)); return n;
    }
    if (basic_kw(s, "UNLOCK")) {
        n = bn_new(BK_UNLOCK, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 6)); return n;
    }
    if (basic_kw(s, "LOCK")) {
        n = bn_new(BK_LOCK, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 4)); return n;
    }
    if (basic_kw(s, "GET")) {
        n = bn_new(BK_GET, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 3)); return n;
    }
    if (basic_kw(s, "PUT")) {
        n = bn_new(BK_PUT, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 3)); return n;
    }
    if (basic_kw(s, "FIELD")) {
        n = bn_new(BK_FIELD, line->source_line, line->label);
        basic_copy(n->a, sizeof(n->a), aft_trim(s + 5)); return n;
    }
    if (basic_kw(s, "ERROR")) {
        n = bn_new(BK_ERROR, line->source_line, line->label);
        basic_copy(n->b, sizeof(n->b), aft_trim(s + 5));
        basic_copy(n->a, sizeof(n->a), "RAISE");
        return n;
    }
    if (_stricmp(s, "END") == 0 || basic_kw(s, "END") ||
        _stricmp(s, "STOP") == 0 || _stricmp(s, "SYSTEM") == 0)
        return bn_new(BK_END, line->source_line, line->label);
    p = strchr(s, '=');
    if (p) {
        n = bn_new(BK_ASSIGN, line->source_line, line->label);
        *p = '\0';
        basic_copy(n->a, sizeof(n->a), aft_trim(s));
        basic_copy(n->b, sizeof(n->b), aft_trim(p + 1));
        return n;
    }
    {
        const char *q=s;while(isalnum((unsigned char)*q)||*q=='_'||*q=='$')q++;
        q=aft_trim((char*)q);
        if(*q && *q!='('){
            char name[256]; size_t nl=(size_t)(q-s);
            if(nl>=sizeof(name))nl=sizeof(name)-1;
            memcpy(name,s,nl);name[nl]='\0';
            n=bn_new(BK_CALL,line->source_line,line->label);
            snprintf(n->a,sizeof(n->a),"%s(%s)",aft_trim(name),aft_trim((char *)q));
            return n;
        }
    }
    n = bn_new(BK_CALL, line->source_line, line->label);
    basic_copy(n->a, sizeof(n->a), s);
    return n;
}


bool basic_split_top_level(const char *text, char parts[][512],
                                  int *part_count, int limit) {
    char copy[768];
    basic_copy(copy, sizeof(copy), text);
    char *part = copy;
    int depth = 0;
    bool quote = false;
    for (char *p = copy; ; p++) {
        if (*p == '"') {
            if (quote && p[1] == '"') { p++; continue; }
            quote = !quote;
        } else if (!quote && *p == '(') {
            depth++;
        } else if (!quote && *p == ')') {
            if (depth == 0) return false;
            depth--;
        } else if (!quote && depth == 0 && *p == ',') {
            *p = '\0';
            if (*part_count >= limit) return false;
            basic_copy(parts[(*part_count)++], 512, aft_trim(part));
            part = p + 1;
            continue;
        }
        if (!*p) break;
    }
    if (quote || depth != 0 || *part_count >= limit) return false;
    basic_copy(parts[(*part_count)++], 512, aft_trim(part));
    return true;
}

