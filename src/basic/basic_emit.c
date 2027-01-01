#define _CRT_SECURE_NO_WARNINGS
#include "basic_internal.h"
#include "basic_runtime_prelude.h"

static int basic_gosub_count(BasicNode *n) {
    int c=0;
    for (; n; n=n->next) {
        if (n->kind==BK_GOSUB) c++;
        if (n->kind==BK_ON) {
            const char*g=basic_find_kw(n->a,"GOSUB");
            if(g){for(const char*p=g+5;*p;p++)if(*p==',')c++;c++;}
        }
        c += basic_gosub_count(n->body);
        c += basic_gosub_count(n->otherwise);
    }
    return c;
}

static void basic_emit_print(Emitter *e, const char *text, bool file,
                             const BasicArrayInfo *arrays, int ac) {
    char copy[768]; basic_copy(copy, sizeof(copy), text);
    char *start=copy, *channel=NULL;
    if (*start=='#') {
        channel=start+1;
        char *comma=strchr(channel, ',');
        if (!comma) comma=strchr(channel, ';');
        if (comma) *comma='\0', start=comma+1; else start+=strlen(start);
    }
    if (file && !channel) file=false;
    char *using = (char *)basic_find_kw(start, "USING");
    if (using) {
        *using='\0';
        char fmt[384], rest[384];
        char *p=aft_trim(using+5);
        char *semi=strchr(p, ';');
        if (!semi) semi=strchr(p, ',');
        if (semi) { *semi='\0'; basic_copy(rest,sizeof(rest),semi+1); }
        else rest[0]='\0';
        basic_copy(fmt,sizeof(fmt),p);
        aft_emit_indent(e);
        aft_emit_text(e, "aft_basic_print_using(%s, ", channel ? channel : "0");
        basic_expr(e,fmt,false,arrays,ac);
        char *rest_end = aft_trim(rest) + strlen(aft_trim(rest));
        bool using_newline = !(rest_end > aft_trim(rest) &&
                               (rest_end[-1] == ';' || rest_end[-1] == ','));
        aft_emit_text(e, ", %d", using_newline ? 1 : 0);
        for (char *q=rest,*part=q;;q++) {
            bool quoted=false;
            if (*q=='"') quoted=!quoted;
            if (((*q==',' || *q==';') && !quoted) || !*q) {
                char sv=*q; *q='\0';
                part=aft_trim(part);
                if (*part) {
                    aft_emit_text(e, ", ");
                    basic_expr(e,part,false,arrays,ac);
                }
                if (!sv) break;
                part=q+1;
            }
        }
        aft_emit_text(e, ");\n");
        return;
    }
    bool quote=false, newline=true; int print_depth=0;
    char *item=start;
    for (char *p=start;;p++) {
        if (*p=='"') quote=!quote;
        else if(!quote&&*p=='(')print_depth++;
        else if(!quote&&*p==')')print_depth--;
        if ((*p==';'||*p==','||! *p) && !quote && print_depth==0) {
            char sep=*p; if (*p) *p='\0';
            item=aft_trim(item);
            bool had_item=*item!=0;
            if (*item) {
                bool num_fn = _strnicmp(item, "LEN(", 4) == 0 ||
                              _strnicmp(item, "ASC(", 4) == 0 ||
                              _strnicmp(item, "INSTR(", 6) == 0 ||
                              _strnicmp(item, "VAL(", 4) == 0 ||
                              _strnicmp(item, "CINT(", 5) == 0 ||
                              _strnicmp(item, "CLNG(", 5) == 0 ||
                              _strnicmp(item, "CSNG(", 5) == 0 ||
                              _strnicmp(item, "CDBL(", 5) == 0 ||
                              _strnicmp(item, "EOF(", 4) == 0 ||
                              _strnicmp(item, "LOC(", 4) == 0 ||
                              _strnicmp(item, "LOF(", 4) == 0;
                bool isstr = !num_fn &&
                             (item[0]=='"' || strchr(item,'$')!=NULL ||
                              basic_fixed_string_size(item)>0);
                if (!isstr && isalpha((unsigned char)item[0])) {
                    bool has_op = false;
                    for (const char *p = item; *p && *p != '('; p++) {
                        if (!isalnum((unsigned char)*p) && *p != '_' &&
                            !isspace((unsigned char)*p)) {
                            has_op = true;
                            break;
                        }
                    }
                    if (!has_op &&
                        basic_deftype[toupper((unsigned char)item[0]) - 'A'] == '$')
                        isstr = true;
                }
                aft_emit_indent(e);
                if (_strnicmp(item,"TAB(",4)==0) {
                    aft_emit_text(e,"aft_basic_tab(%s,",channel?channel:"0");
                    basic_expr(e,aft_trim(item+3),false,arrays,ac);
                    aft_emit_text(e,");\n");
                } else if (_strnicmp(item,"SPC(",4)==0) {
                    aft_emit_text(e,"aft_basic_spc(%s,",channel?channel:"0");
                    basic_expr(e,aft_trim(item+3),false,arrays,ac);
                    aft_emit_text(e,");\n");
                } else {
                    aft_emit_text(e,isstr?"aft_basic_print_str(%s,":"aft_basic_print_num(%s,",
                                  channel?channel:"0");
                    basic_expr(e,item,false,arrays,ac);
                    aft_emit_text(e,");\n");
                }
            }
            if (!sep) { if(had_item)newline=true; break; }
            aft_emit_indent(e);
            aft_emit_text(e,"aft_basic_separator(%s,%c);\n",channel?channel:"0",
                          sep==','?'1':'0');
            newline=false; item=p+1;
        }
    }
    if (newline) {
        aft_emit_indent(e);
        aft_emit_text(e,"aft_basic_print_nl(%s);\n",channel?channel:"0");
    }
}

static void basic_emit_nodes(Emitter *e, BasicNode *n, bool cpp,
                             const BasicArrayInfo *arrays, int ac,
                             const int *targets, int tc, int *retid,
                             int maxret, bool in_proc);

static void basic_assign_emit_ids(BasicNode *n, int *next_id) {
    for (; n; n = n->next) {
        n->emit_id = ++*next_id;
        basic_assign_emit_ids(n->body, next_id);
        basic_assign_emit_ids(n->otherwise, next_id);
    }
}

static void basic_emit_resume_cases(Emitter *e, BasicNode *n, bool next) {
    for (; n; n = n->next) {
        aft_emit_indent(e);
        aft_emit_text(e, "case %d: goto aft_%s_%d;\n",
                      n->emit_id, next ? "resume" : "exec", n->emit_id);
        if (n->kind == BK_SUB || n->kind == BK_FUNCTION) continue;
        basic_emit_resume_cases(e, n->body, next);
        basic_emit_resume_cases(e, n->otherwise, next);
    }
}

static bool basic_is_error_handler_target(const BasicNode *n, int label) {
    for (; n; n = n->next) {
        if (n->kind == BK_ERROR && basic_kw(n->a, "GOTO") &&
            atoi(aft_trim((char *)n->a + 4)) == label)
            return true;
        if (basic_is_error_handler_target(n->body, label) ||
            basic_is_error_handler_target(n->otherwise, label))
            return true;
    }
    return false;
}

static int basic_resume_handler_target(const BasicNode *n,
                                       const BasicNode *resume_node) {
    int target = 0;
    bool in_handler = false;
    for (; n; n = n->next) {
        if (n->kind == BK_ERROR && basic_kw(n->a, "GOTO")) {
            target = atoi(aft_trim((char *)n->a + 4));
            in_handler = false;
        } else if (target && n->label == target) {
            in_handler = true;
        }
        if (n == resume_node) return in_handler ? target : 0;
    }
    return 0;
}

static void basic_emit_assignment(Emitter *e, BasicNode *n,
                                  const BasicArrayInfo *arrays,int ac) {
    if (_strnicmp(n->a, "MID$(", 5) == 0) {
        char mcopy[512]; basic_copy(mcopy, sizeof(mcopy), n->a + 5);
        char *cl = strrchr(mcopy, ')'); if (cl) *cl = '\0';
        char parts[8][512]; int pc = 0;
        if (basic_split_top_level(mcopy, parts, &pc, 8) && pc >= 2) {
            aft_emit_indent(e);
            aft_emit_text(e, "aft_basic_mid_assign(");
            basic_emit_lvalue(e, aft_trim(parts[0]), arrays, ac);
            aft_emit_text(e, ", aft_basic_i32(");
            basic_expr(e, aft_trim(parts[1]), false, arrays, ac);
            aft_emit_text(e, "), ");
            if (pc >= 3) {
                aft_emit_text(e, "aft_basic_i32(");
                basic_expr(e, aft_trim(parts[2]), false, arrays, ac);
                aft_emit_text(e, ")");
            } else {
                aft_emit_text(e, "-1");
            }
            aft_emit_text(e, ", ");
            basic_expr(e, n->b, false, arrays, ac);
            aft_emit_text(e, ");\n");
            return;
        }
    }
    char type=0; bool str=false; char clean[128];
    basic_ident_lvalue(n->a,clean,sizeof(clean),&str,&type);
    int fixed_size=basic_fixed_string_size(n->a);
    int scale=basic_fixed_decimal_scale(n->a);
    const BasicUdt *whole_udt=!strchr(n->a,'.')?
        basic_variable_udt_name(n->a,basic_program_root):NULL;
    aft_emit_indent(e);
    if (fixed_size) {
        aft_emit_text(e,"aft_basic_setfixed(");
        basic_emit_lvalue(e,n->a,arrays,ac);
        aft_emit_text(e,",%d,",fixed_size+1);
        basic_expr(e,n->b,false,arrays,ac);
        aft_emit_text(e,");\n");
    } else if (whole_udt) {
        basic_emit_lvalue(e,n->a,arrays,ac);
        aft_emit_text(e," = ");
        basic_expr(e,n->b,false,arrays,ac);
        aft_emit_text(e,";\n");
    } else if (str) {
        if (basic_active_result[0] &&
            _stricmp(clean,basic_active_result)==0)
            aft_emit_text(e,"aft_basic_setstr(aft_result_%s,sizeof(aft_result_%s),",
                          clean, clean);
        else if (!strchr(n->a,'('))
            aft_emit_text(e,"aft_basic_setstr(%s,sizeof(%s),",clean,clean);
        else {
            aft_emit_text(e,"aft_basic_setstr(");
            basic_emit_lvalue(e,n->a,arrays,ac);
            aft_emit_text(e,",256,");
        }
        if (strchr(n->b,'+')) {
            char expr[768]; basic_copy(expr,sizeof(expr),n->b);
            char *plus=NULL; bool q=false; int dep=0;
            for(char *p=expr;*p;p++){if(*p=='"')q=!q;else if(!q&&*p=='(')dep++;else if(!q&&*p==')')dep--;else if(!q&&!dep&&*p=='+'){plus=p;break;}}
            if (plus) {
                *plus='\0';
                aft_emit_text(e,"aft_basic_concat(");
                basic_expr(e,aft_trim(expr),false,arrays,ac); aft_emit_text(e,",");
                basic_expr(e,aft_trim(plus+1),false,arrays,ac); aft_emit_text(e,")");
            } else basic_expr(e,n->b,false,arrays,ac);
        } else basic_expr(e,n->b,false,arrays,ac);
        aft_emit_text(e,");\n");
    } else {
        if(strchr(n->a,'.')) {
            basic_emit_lvalue(e,n->a,arrays,ac);
        } else {
            aft_emit_text(e,"*");
            if (!strchr(n->a,'(')) {
            if(basic_active_result[0] &&
               _stricmp(clean,basic_active_result)==0)
                aft_emit_text(e,"&aft_result_%s",clean);
            else {
                aft_emit_text(e,"&");
                basic_emit_lvalue(e,n->a,arrays,ac);
            }
            } else basic_emit_lvalue(e,n->a,arrays,ac);
        }
        aft_emit_text(e," = ");
        if (!str && type=='%') aft_emit_text(e,"aft_basic_i16(");
        else if (!str && type=='&') aft_emit_text(e,"aft_basic_i32(");
        else if (scale) aft_emit_text(e,"aft_basic_fixed(");
        basic_expr(e,n->b,false,arrays,ac);
        if (scale) aft_emit_text(e,",%d)",scale);
        else if (!str && (type=='%'||type=='&')) aft_emit_text(e,")");
        aft_emit_text(e,";\n");
    }
}

static void basic_emit_case_test(Emitter *e, const char *selector,
                                 const char *test,
                                 const BasicArrayInfo *arrays, int ac) {
    char copy[768]; basic_copy(copy, sizeof(copy), test);
    char *item = aft_trim(copy);
    if (!item[0] || _stricmp(item, "ELSE") == 0) {
        aft_emit_text(e, "1");
        return;
    }
    if (basic_kw(item, "IS")) {
        item = aft_trim(item + 2);
        const char *value = item;
        const char *op = NULL;
        if (basic_is_closer(item, "<=") || basic_is_closer(item, ">=") ||
            basic_is_closer(item, "<>") || item[0] == '=' ||
            item[0] == '<' || item[0] == '>') {
            if (item[1] == '=' || item[1] == '>') op = item, value = item + 2;
            else op = item, value = item + 1;
        }
        if (!op) { aft_emit_text(e, "0"); return; }
        char relation[3] = {op[0], op[1] && (op[1] == '=' || op[1] == '>') ? op[1] : '\0', '\0'};
        aft_emit_text(e, "("); basic_expr(e, selector, false, arrays, ac);
        aft_emit_text(e, ") %s (", strcmp(relation, "<>") == 0 ? "!=" : relation);
        basic_expr(e, aft_trim((char *)value), false, arrays, ac);
        aft_emit_text(e, ")");
        return;
    }
    char parts[16][512]; int count = 0;
    if (!basic_split_top_level(item, parts, &count, 16)) {
        aft_emit_text(e, "0");
        return;
    }
    for (int i = 0; i < count; i++) {
        if (i) aft_emit_text(e, " || ");
        char *to = (char *)basic_find_kw(parts[i], "TO");
        if (count > 1 || to) aft_emit_text(e, "(");
        if (to) {
            *to = '\0';
            aft_emit_text(e, "("); basic_expr(e, selector, false, arrays, ac);
            aft_emit_text(e, ") >= ("); basic_expr(e, aft_trim(parts[i]), false, arrays, ac);
            aft_emit_text(e, ") && ("); basic_expr(e, selector, false, arrays, ac);
            aft_emit_text(e, ") <= ("); basic_expr(e, aft_trim(to + 2), false, arrays, ac);
            aft_emit_text(e, ")");
        } else {
            aft_emit_text(e, "("); basic_expr(e, selector, false, arrays, ac);
            aft_emit_text(e, ") == ("); basic_expr(e, aft_trim(parts[i]), false, arrays, ac);
            aft_emit_text(e, ")");
        }
        if (count > 1 || to) aft_emit_text(e, ")");
    }
}

void basic_emit_call(Emitter *e, const char *text,
                            const BasicArrayInfo *arrays, int ac) {
    char call[768]; basic_copy(call, sizeof(call), text);
    char *open = strchr(call, '('), *close = open ? strrchr(open, ')') : NULL;
    if (!open || !close) { basic_expr(e, text, false, arrays, ac); return; }
    *open = '\0'; *close = '\0';
    char name[128]; basic_ident(aft_trim(call), name, sizeof(name), NULL, NULL);
    BasicProcSignature *sig = basic_find_proc_signature(name);
    char args[32][512]; int argc = 0;
    basic_split_top_level(open + 1, args, &argc, 32);
    if (argc == 1 && !args[0][0]) argc = 0;
    aft_emit_text(e, "%s(", name);
    int emitted = sig ? sig->param_count : argc;
    for (int i = 0; i < emitted; i++) {
        if (i) aft_emit_text(e, ", ");
        if (sig && i >= argc) {
            if (sig->byref[i] || !sig->has_default[i]) aft_emit_text(e, "0");
            else basic_expr(e, sig->defaults[i], false, arrays, ac);
        } else if (sig && sig->byref[i]) {
            bool string_param = false;
            char param_name[128];
            basic_ident(sig->params[i], param_name, sizeof(param_name), &string_param, NULL);
            if (sig->arrays[i]) {
                char actual_array[128];basic_copy(actual_array,sizeof(actual_array),aft_trim(args[i]));
                char *empty=strchr(actual_array,'(');if(empty)*empty='\0';
                char clean[128];basic_ident(actual_array,clean,sizeof(clean),NULL,NULL);
                aft_emit_text(e,"&%s",clean);
            } else if (string_param) basic_emit_lvalue(e, aft_trim(args[i]), arrays, ac);
            else {
                char *actual = aft_trim(args[i]);
                bool addressable = (isalpha((unsigned char)actual[0]) ||
                                    actual[0] == '_');
                if (addressable) {
                    aft_emit_text(e, "&("); basic_emit_lvalue(e, actual, arrays, ac);
                    aft_emit_text(e, ")");
                } else {
                    aft_emit_text(e, "aft_basic_byref(");
                    basic_expr(e, actual, false, arrays, ac);
                    aft_emit_text(e, ")");
                }
            }
        } else if (sig && argc > i) {
            basic_expr(e, aft_trim(args[i]), false, arrays, ac);
        } else basic_expr(e, args[i], false, arrays, ac);
    }
    aft_emit_text(e, ")");
}

static void basic_emit_nodes(Emitter *e, BasicNode *n, bool cpp,
                             const BasicArrayInfo *arrays, int ac,
                             const int *targets, int tc, int *retid,
                             int maxret, bool in_proc) {
    (void)cpp; (void)maxret;
    for (;n;n=n->next) {
        aft_emit_text(e,"aft_exec_%d:\n",n->emit_id);
        if (n->label > 0 &&
            basic_is_error_handler_target(basic_resume_root, n->label)) {
            aft_emit_text(e, "goto aft_error_skip_%d;\n", n->label);
        }
        bool emitted_label=false;
        if (n->label>0) {
            for(int i=0;i<tc;i++) if(targets[i]==n->label) {
                aft_emit_text(e,"aft_line_%d:\n",n->label); emitted_label=true; break;
            }
        }
        (void)emitted_label;
        aft_emit_indent(e);
        aft_emit_text(e,"if (!aft_error_handling) aft_basic_erl=%d;\n",
                      n->label?n->label:n->line);
        aft_emit_map(e,n->line,1,
                     n->kind==BK_GOSUB||n->kind==BK_ERROR||n->kind==BK_PRINT||
                     n->kind==BK_INPUT||n->kind==BK_OPEN||n->kind==BK_CLOSE||
                     n->kind==BK_FIELD||n->kind==BK_GET||n->kind==BK_PUT||
                     n->kind==BK_SEEK||n->kind==BK_LOCK||n->kind==BK_UNLOCK
                     ? AFT_CONFIDENCE_APPROXIMATE : AFT_CONFIDENCE_SUPPORTED);
        switch(n->kind) {
        case BK_ASSIGN: basic_emit_assignment(e,n,arrays,ac); break;
        case BK_DIM: break;
        case BK_REDIM: {
            char copy[768]; basic_copy(copy, sizeof(copy), n->a);
            bool preserve = basic_kw(copy, "PRESERVE");
            char *decl = aft_trim(copy + (preserve ? 8 : 0));
            char *op = strchr(decl, '('), *cl = op ? strrchr(op, ')') : NULL;
            if (op && cl) {
                *op = '\0'; *cl = '\0';
                char clean[128]; bool str; int dims = 1;
                basic_ident(aft_trim(decl), clean, sizeof(clean), &str, NULL);
                for (char *q = op + 1; *q; q++) if (*q == ',') dims++;
                aft_emit_indent(e);
                if (basic_find_kw(op + 1, "TO")) {
                    aft_emit_text(e, "%s(&%s,%d,%d",
                                  preserve ? "aft_basic_array_preserve_range" :
                                             "aft_basic_array_init_range",
                                  clean, str ? 1 : 0, dims);
                    char dcopy[512]; basic_copy(dcopy, sizeof(dcopy), op + 1);
                    char dparts[8][512]; int dc = 0;
                    basic_split_top_level(dcopy, dparts, &dc, 8);
                    for (int di = 0; di < dc; di++) {
                        char *tok = aft_trim(dparts[di]);
                        char *to = (char *)basic_find_kw(tok, "TO");
                        aft_emit_text(e, ", ");
                        if (to) {
                            *to = '\0';
                            aft_emit_text(e, "(double)(");
                            basic_expr(e, aft_trim(tok), false, arrays, ac);
                            aft_emit_text(e, "), (double)(");
                            basic_expr(e, aft_trim(to + 2), false, arrays, ac);
                            aft_emit_text(e, ")");
                        } else {
                            aft_emit_text(e, "(double)aft_basic_option_base, (double)(");
                            basic_expr(e, tok, false, arrays, ac);
                            aft_emit_text(e, ")");
                        }
                    }
                    aft_emit_text(e, ");\n");
                } else {
                    aft_emit_text(e, "%s(&%s,%d,%d,aft_basic_option_base,",
                                  preserve ? "aft_basic_array_preserve" :
                                             "aft_basic_array_init",
                                  clean, str ? 1 : 0, dims);
                    basic_emit_args(e, op + 1, arrays, ac);
                    aft_emit_text(e, ");\n");
                }
            }
            break;
        }
        case BK_PRINT:
            if (strcmp(n->c, "WRITE") == 0) {
                char wcopy[768]; basic_copy(wcopy, sizeof(wcopy), n->a);
                char *wp = aft_trim(wcopy);
                char ch[64] = "0";
                if (*wp == '#') {
                    wp++;
                    char *comma = strchr(wp, ',');
                    if (comma) {
                        *comma = '\0';
                        basic_copy(ch, sizeof(ch), aft_trim(wp));
                        wp = aft_trim(comma + 1);
                    }
                }
                char parts[32][512]; int pc = 0;
                if (wp[0] && basic_split_top_level(wp, parts, &pc, 32)) {
                    for (int pi = 0; pi < pc; pi++) {
                        char *item = aft_trim(parts[pi]);
                        bool isstr = item[0] == '"' || strchr(item, '$') != NULL ||
                                     basic_fixed_string_size(item) > 0;
                        if (!isstr && isalpha((unsigned char)item[0])) {
                            bool has_op = false;
                            for (const char *q = item; *q && *q != '('; q++) {
                                if (!isalnum((unsigned char)*q) && *q != '_' &&
                                    !isspace((unsigned char)*q)) { has_op = true; break; }
                            }
                            if (!has_op && basic_deftype[toupper((unsigned char)item[0]) - 'A'] == '$')
                                isstr = true;
                        }
                        if (pi > 0) {
                            aft_emit_indent(e);
                            aft_emit_text(e, "aft_basic_print_str(%s,\",\");\n", ch);
                        }
                        aft_emit_indent(e);
                        aft_emit_text(e, isstr ? "aft_basic_write_str(%s,"
                                               : "aft_basic_write_num(%s,", ch);
                        basic_expr(e, item, false, arrays, ac);
                        aft_emit_text(e, ");\n");
                    }
                }
                aft_emit_indent(e);
                aft_emit_text(e, "aft_basic_print_nl(%s);\n", ch);
            } else {
                basic_emit_print(e,n->a,n->a[0]=='#',arrays,ac);
            }
            break;
        case BK_INPUT: {
            char copy[768]; basic_copy(copy,sizeof(copy),n->a);
            char *var=copy, *prompt=NULL, *channel_expr="0";
            if (*var=='#') { var++; char *c=strchr(var,','); if(c){*c='\0';channel_expr=var;var=c+1;} }
            char *semi=strchr(var,';');
            if(semi){*semi='\0';prompt=aft_trim(var);var=aft_trim(semi+1);}
            if(prompt){aft_emit_indent(e);aft_emit_text(e,"aft_basic_prompt(");basic_expr(e,prompt,false,arrays,ac);aft_emit_text(e,");\n");}
            char parts[32][512]; int pc=0;
            if(!basic_split_top_level(var,parts,&pc,32)) {
                aft_emit_indent(e);aft_emit_text(e,"aft_basic_error(5);\n");
            } else for(int pi=0;pi<pc;pi++) {
                char *target=aft_trim(parts[pi]);
                char clean[128];bool st;char type;
                basic_ident_lvalue(target,clean,sizeof(clean),&st,&type);
                aft_emit_indent(e);
                if (n->b[0]) {
                    aft_emit_text(e,"aft_basic_line_input(%s,",channel_expr);
                    basic_emit_lvalue(e,target,arrays,ac);aft_emit_text(e,",256);\n");
                } else if (st) {
                    aft_emit_text(e,"aft_basic_input_str(%s,",channel_expr);
                    basic_emit_lvalue(e,target,arrays,ac);aft_emit_text(e,",256);\n");
                } else if(strchr(target,'(')) {
                    aft_emit_text(e,"aft_basic_input_num(%s,",channel_expr);
                    aft_emit_text(e,"&(");basic_emit_lvalue(e,target,arrays,ac);aft_emit_text(e,"));\n");
                } else if(type=='#') {
                    aft_emit_text(e,"aft_basic_input_num(%s,&%s);\n",channel_expr,clean);
                } else {
                    aft_emit_text(e,"{ double aft_in_%d_%d; aft_basic_input_num(%s,&aft_in_%d_%d); %s = ",
                                  n->line,pi,channel_expr,n->line,pi,clean);
                    aft_emit_text(e,"%s(aft_in_%d_%d); }\n",
                                  type=='%'?"aft_basic_i16":type=='&'?"aft_basic_i32":"(double)",
                                  n->line,pi);
                }
            }
            break;
        }
        case BK_IF:
            aft_emit_indent(e);aft_emit_text(e,"if (");basic_condition(e,n->a,arrays,ac);aft_emit_text(e,") {\n");
            e->indent++; basic_emit_nodes(e,n->body,false,arrays,ac,targets,tc,retid,maxret,in_proc);e->indent--;
            aft_emit_indent(e);aft_emit_text(e,"}");
            if(n->otherwise){aft_emit_text(e," else {\n");e->indent++;basic_emit_nodes(e,n->otherwise,false,arrays,ac,targets,tc,retid,maxret,in_proc);e->indent--;aft_emit_indent(e);aft_emit_text(e,"}");}
            aft_emit_text(e,"\n");break;
        case BK_SELECT: {
            bool had_else = false;
            BasicNode *arm = n->body;
            int arm_index = 0;
            while (arm) {
                if (arm->kind == BK_CASE) {
                    aft_emit_indent(e);
                    aft_emit_text(e, "%s(", arm_index ? "} else if " : "if ");
                    if (_stricmp(aft_trim(arm->a), "ELSE") == 0) {
                        had_else = true;
                        aft_emit_text(e, "1");
                    } else {
                        basic_emit_case_test(e, n->a, arm->a, arrays, ac);
                    }
                    aft_emit_text(e, ") {\n");
                    e->indent++;
                    basic_emit_nodes(e, arm->body, cpp, arrays, ac, targets, tc,
                                     retid, maxret, in_proc);
                    e->indent--;
                    arm_index++;
                }
                arm = arm->next;
            }
            if (arm_index) {
                aft_emit_indent(e); aft_emit_text(e, "}\n");
            }
            (void)had_else;
            break;
        }
        case BK_FOR: {
            int loop_id=++basic_loop_id;
            basic_active_for[basic_active_for_count++]=loop_id;
            char clean[128], type = 0;
            basic_ident(n->a,clean,sizeof(clean),NULL,&type);
            aft_emit_indent(e);aft_emit_text(e,"%s = ",clean);
            if(type=='%'||type=='&') aft_emit_text(e,"%s(",type=='%'?"aft_basic_i16":"aft_basic_i32");
            basic_expr(e,n->b,false,arrays,ac);
            if(type=='%'||type=='&') aft_emit_text(e,")");
            aft_emit_text(e,";\n");
            aft_emit_indent(e);aft_emit_text(e,"for (;;) {\n");e->indent++;
            aft_emit_indent(e);aft_emit_text(e,"if ((");basic_expr(e,n->d[0]?n->d:"1",false,arrays,ac);
            aft_emit_text(e,") == 0) aft_basic_fatal(\"FOR STEP is zero\");\n");
            aft_emit_indent(e);aft_emit_text(e,"if ((");basic_expr(e,n->d[0]?n->d:"1",false,arrays,ac);
            aft_emit_text(e,") >= 0 ? %s > (",clean);basic_expr(e,n->c,false,arrays,ac);
            aft_emit_text(e,") : %s < (",clean);basic_expr(e,n->c,false,arrays,ac);aft_emit_text(e,")) break;\n");
            basic_emit_nodes(e,n->body,false,arrays,ac,targets,tc,retid,maxret,in_proc);
            aft_emit_indent(e);aft_emit_text(e,"%s = ",clean);
            if(type=='%'||type=='&') aft_emit_text(e,"%s(",type=='%'?"aft_basic_i16":"aft_basic_i32");
            aft_emit_text(e,"%s + (",clean);basic_expr(e,n->d[0]?n->d:"1",false,arrays,ac);aft_emit_text(e,")");
            if(type=='%'||type=='&') aft_emit_text(e,")");
            aft_emit_text(e,";\n");
            e->indent--;aft_emit_indent(e);aft_emit_text(e,"}\n");
            basic_active_for_count--;
            aft_emit_text(e,"aft_exit_for_%d:\n",loop_id);
            break;
        }
        case BK_WHILE:
        case BK_DO:
            {
            int do_id=0;
            if(n->kind==BK_DO) {
                do_id=++basic_loop_id;
                basic_active_do[basic_active_do_count++]=do_id;
            }
            aft_emit_indent(e);
            if(n->kind==BK_WHILE){aft_emit_text(e,"while (");basic_condition(e,n->a,arrays,ac);aft_emit_text(e,") {\n");}
            else if(n->a[0] && basic_kw(n->a,"WHILE")){aft_emit_text(e,"while (");basic_condition(e,aft_trim(n->a+5),arrays,ac);aft_emit_text(e,") {\n");}
            else if(n->a[0] && basic_kw(n->a,"UNTIL")){aft_emit_text(e,"while (!(");basic_condition(e,aft_trim(n->a+5),arrays,ac);aft_emit_text(e,")) {\n");}
            else {aft_emit_text(e,"do {\n");}
            e->indent++;basic_emit_nodes(e,n->body,false,arrays,ac,targets,tc,retid,maxret,in_proc);e->indent--;
            aft_emit_indent(e);
            if(n->kind==BK_DO && !n->a[0]){
                aft_emit_text(e,"} while (");
                if(basic_kw(n->c,"WHILE")) basic_condition(e,aft_trim(n->c+5),arrays,ac);
                else if(basic_kw(n->c,"UNTIL")) {aft_emit_text(e,"!(");basic_condition(e,aft_trim(n->c+5),arrays,ac);aft_emit_text(e,")");}
                else aft_emit_text(e,"1");
                aft_emit_text(e,");\n");
            } else aft_emit_text(e,"}\n");
            if(n->kind==BK_DO) {
                basic_active_do_count--;
                aft_emit_text(e,"aft_exit_do_%d:\n",do_id);
            }
            break;
            }
        case BK_GOTO:aft_emit_indent(e);aft_emit_text(e,"goto aft_line_%d;\n",atoi(n->a));break;
        case BK_GOSUB:{
            int id=++*retid;
            aft_emit_indent(e);aft_emit_text(e,"if (aft_gosub_sp>=64) aft_basic_fatal(\"GOSUB stack overflow\");\n");
            aft_emit_indent(e);aft_emit_text(e,"aft_gosub_stack[aft_gosub_sp++]=%d; goto aft_line_%d;\n",id,atoi(n->a));
            aft_emit_text(e,"aft_return_%d:\n",id);break;
        }
        case BK_RETURN:
            aft_emit_indent(e);aft_emit_text(e,"if (!aft_gosub_sp) aft_basic_fatal(\"RETURN without GOSUB\");\n");
            aft_emit_indent(e);aft_emit_text(e,"switch (aft_gosub_sp ? aft_gosub_stack[--aft_gosub_sp] : 0) {\n");
            for(int i=1;i<=maxret;i++){aft_emit_indent(e);aft_emit_text(e,"case %d: goto aft_return_%d;\n",i,i);}
            aft_emit_indent(e);aft_emit_text(e,"default: return %s;\n",in_proc?"0":"0");aft_emit_indent(e);aft_emit_text(e,"}\n");break;
        case BK_END:
            aft_emit_indent(e);
            if (in_proc) aft_emit_text(e,"aft_error_target=aft_saved_error_target; aft_error_handling=aft_saved_error_handling; aft_error_resume_next=aft_saved_error_resume_next; ");
            if (in_proc && basic_active_result[0])
                aft_emit_text(e,"return aft_result_%s;\n",basic_active_result);
            else aft_emit_text(e,"return%s;\n",in_proc?"":" 0");
            break;
        case BK_ON:{
            char *go=(char *)basic_find_kw(n->a,"GOTO");
            if(!go)go=(char *)basic_find_kw(n->a,"GOSUB");
            if(go){bool sub=_strnicmp(go,"GOSUB",5)==0;size_t before=(size_t)(go-n->a);char expr[256];memcpy(expr,n->a,before);expr[before]='\0';
                aft_emit_indent(e);aft_emit_text(e,"switch (aft_basic_cint(");basic_expr(e,aft_trim(expr),false,arrays,ac);aft_emit_text(e,")) {\n");
                char list[512];basic_copy(list,sizeof(list),aft_trim(go+(sub?5:4)));
                char *part=list;int ix=1;
                for(char*p=list;;p++) if(*p==','||!*p) {
                    char sv=*p;*p='\0';
                    aft_emit_indent(e);aft_emit_text(e,"case %d: ",ix);
                    if (sub) {
                        int id=++*retid;
                        aft_emit_text(e,"if(aft_gosub_sp>=64)aft_basic_fatal(\"GOSUB stack overflow\"); aft_gosub_stack[aft_gosub_sp++]=%d; ",id);
                    }
                    aft_emit_text(e,"goto aft_line_%d;\n",atoi(aft_trim(part)));
                    ix++;
                    if(!sv) break;
                    part=p+1;
                }
                aft_emit_indent(e);aft_emit_text(e,"default: break;\n");aft_emit_indent(e);aft_emit_text(e,"}\n");
                if (sub) {
                    char list2[512];basic_copy(list2,sizeof(list2),aft_trim(go+5));
                    int saved_start=*retid-ix+2;
                    int id=saved_start;
                    for(char *p=list2;;p++) if(*p==','||!*p) {
                        char sv=*p; *p='\0';
                        aft_emit_text(e,"aft_return_%d:\n",id++);
                        if(!sv) break;
                    }
                }
            }break;
        }
        case BK_SWAP:{
            const char *comma=strchr(n->a,',');if(!comma)break;
            char left[256],right[256];size_t len=(size_t)(comma-n->a);if(len>=sizeof(left))len=sizeof(left)-1;memcpy(left,n->a,len);left[len]='\0';basic_copy(right,sizeof(right),comma+1);
            aft_emit_indent(e);aft_emit_text(e,"aft_basic_swap(&(");basic_emit_lvalue(e,aft_trim(left),arrays,ac);aft_emit_text(e,"),&(");basic_emit_lvalue(e,aft_trim(right),arrays,ac);aft_emit_text(e,"),sizeof(");basic_emit_lvalue(e,aft_trim(left),arrays,ac);aft_emit_text(e,"));\n");break;
        }
        case BK_ERASE:{
            char *part=n->a;
            for(char*p=part;;p++)if(*p==','||!*p){char sv=*p;*p='\0';char clean[128];basic_ident(aft_trim(part),clean,sizeof(clean),NULL,NULL);aft_emit_indent(e);aft_emit_text(e,"aft_basic_free(&%s);\n",clean);if(!sv)break;part=p+1;}
            break;
        }
        case BK_OPEN:{
            aft_emit_indent(e);aft_emit_text(e,"aft_basic_open(");
            const char *as=basic_find_kw(n->a,"AS"),*forp=basic_find_kw(n->a,"FOR");
            if(!forp){
                char copy[768]; basic_copy(copy, sizeof(copy), n->a);
                char parts[8][512]; int pc = 0;
                if (basic_split_top_level(copy, parts, &pc, 8) && pc == 3) {
                    char *m = aft_trim(parts[0]);
                    char *ch = aft_trim(parts[1]);
                    char *fn = aft_trim(parts[2]);
                    char mc = (char)toupper((unsigned char)(m[0] == '"' ? m[1] : m[0]));
                    const char *mode_name =
                        mc == 'I' ? "INPUT" :
                        mc == 'O' ? "OUTPUT" :
                        mc == 'A' ? "APPEND" :
                        mc == 'R' ? "RANDOM" : "BINARY";
                    aft_emit_text(e, "%s,", ch[0] == '#' ? ch + 1 : ch);
                    basic_expr(e, fn, false, arrays, ac);
                    aft_emit_text(e, ",\"%s\");\n", mode_name);
                }
                break;
            }
            char fn[384];size_t fl=(size_t)(forp-n->a);if(fl>=sizeof(fn))fl=sizeof(fn)-1;memcpy(fn,n->a,fl);fn[fl]='\0';
            char mode[64],channel[32];basic_copy(mode,sizeof(mode),aft_trim((char*)forp+3));
            char *mend=(char*)basic_find_kw(mode,"AS");if(mend)*mend='\0';
            basic_copy(channel,sizeof(channel),as?aft_trim((char*)as+2):"1");
            aft_emit_text(e,"%s,",channel[0]=='#'?channel+1:channel);basic_expr(e,aft_trim(fn),false,arrays,ac);aft_emit_text(e,",\"%s\");\n",mode);
            break;
        }
        case BK_CLOSE:
            {
                if(!n->a[0]){aft_emit_indent(e);aft_emit_text(e,"aft_basic_close(0);\n");break;}
                char copy[256];basic_copy(copy,sizeof(copy),n->a);char*part=copy;
                for(char*p=part;;p++)if(*p==','||!*p){char sv=*p;*p='\0';part=aft_trim(part);aft_emit_indent(e);aft_emit_text(e,"aft_basic_close(%s);\n",part+(*part=='#'));if(!sv)break;part=p+1;}
            }break;
        case BK_SEEK: {
            char copy[384]; basic_copy(copy, sizeof(copy), n->a);
            char *comma = strchr(copy, ',');
            if (!comma) { aft_emit_indent(e); aft_emit_text(e, "aft_basic_error(5);\n"); break; }
            *comma = '\0';
            aft_emit_indent(e); aft_emit_text(e, "aft_basic_seek(%s, ",
                          aft_trim(copy) + (*aft_trim(copy) == '#'));
            basic_expr(e, aft_trim(comma + 1), false, arrays, ac);
            aft_emit_text(e, ");\n");
            break;
        }
        case BK_LOCK:
        case BK_UNLOCK: {
            char copy[512]; basic_copy(copy, sizeof(copy), n->a);
            char *comma = strchr(copy, ',');
            char *to = (char *)basic_find_kw(copy, "TO");
            long start_default = n->kind == BK_LOCK ? 1 : 1;
            (void)start_default;
            if (comma) *comma = '\0';
            if (to) *to = '\0';
            aft_emit_indent(e);
            aft_emit_text(e, "aft_basic_lock(%s,", aft_trim(copy) + (*aft_trim(copy) == '#'));
            basic_expr(e, comma ? aft_trim(comma + 1) : "1", false, arrays, ac);
            aft_emit_text(e, ",");
            basic_expr(e, to ? aft_trim(to + 2) : "-1", false, arrays, ac);
            aft_emit_text(e, ",%d);\n", n->kind == BK_LOCK ? 1 : 0);
            break;
        }
        case BK_FIELD: {
            char copy[768];basic_copy(copy,sizeof(copy),n->a);
            char *channel=copy+(*copy=='#'),*comma=strchr(channel,',');
            if(!comma) break;
            *comma='\0';
            char *part=comma+1;
            for(char*p=part;;p++){
                if(*p==','||!*p) {
                    char saved=*p;*p='\0';
                    char *as=(char*)basic_find_kw(part,"AS");
                    if(as){
                        *as='\0';
                        char *target=aft_trim(as+2),clean[128];bool str;
                        basic_ident_lvalue(target,clean,sizeof(clean),&str,NULL);
                        aft_emit_indent(e);
                        aft_emit_text(e,"aft_basic_field(%s,aft_basic_i32(",channel);
                        basic_expr(e,aft_trim(part),false,arrays,ac);
                        aft_emit_text(e,") ,%s);\n",clean);
                    }
                    if(!saved)break;
                    part=p+1;
                }
            }
            break;
        }
        case BK_GET:
        case BK_PUT:{
            char copy[512];basic_copy(copy,sizeof(copy),n->a);
            char *ch=copy+(*copy=='#'),*comma=strchr(ch,',');if(!comma)break;*comma='\0';
            char *rec=aft_trim(comma+1),*vc=strchr(rec,',');if(vc)*vc='\0',vc=aft_trim(vc+1);else vc=NULL;
            const BasicUdt *record_udt=vc?basic_variable_udt_name(vc,basic_program_root):NULL;
            aft_emit_indent(e);
            if(record_udt){
                aft_emit_text(e,"aft_basic_%s_%s(%s,",
                              n->kind==BK_GET?"get":"put",record_udt->name,ch);
                basic_expr(e,rec,false,arrays,ac);
                aft_emit_text(e,",&(");basic_emit_lvalue(e,vc,arrays,ac);
                aft_emit_text(e,"));\n");break;
            }
            if(n->kind==BK_GET)aft_emit_text(e,"aft_basic_get(%s,",ch);
            else aft_emit_text(e,"aft_basic_put(%s,",ch);
            basic_expr(e,rec,false,arrays,ac);            aft_emit_text(e,", ");
            if(vc) {
                aft_emit_text(e,"&(");basic_emit_lvalue(e,vc,arrays,ac);aft_emit_text(e,"), sizeof(");
                basic_emit_lvalue(e,vc,arrays,ac);aft_emit_text(e,")");
            } else aft_emit_text(e,"NULL, 0");
            aft_emit_text(e,");\n");break;
        }
        case BK_CALL:aft_emit_indent(e);basic_emit_call(e,n->a,arrays,ac);aft_emit_text(e,";\n");break;
        case BK_READ: {
            char parts[32][512]; int part_count=0;
            if (!basic_split_top_level(n->a,parts,&part_count,32)) {
                aft_emit_text(e,"aft_basic_fatal(\"READ has too many targets\");\n");
                break;
            }
            for(int ri=0;ri<part_count;ri++) {
                char *var=aft_trim(parts[ri]),clean[128];bool st;
                char type;
                basic_ident_lvalue(var,clean,sizeof(clean),&st,&type);
                aft_emit_indent(e);
                if(st && strchr(var,'(')) {
                    aft_emit_text(e,"aft_basic_setstr(");basic_emit_lvalue(e,var,arrays,ac);
                    aft_emit_text(e,",256,aft_basic_next_data());\n");
                } else if(st) aft_emit_text(e,"aft_basic_setstr(%s,sizeof(%s),aft_basic_next_data());\n",clean,clean);
                else {
                    if(strchr(var,'(')) {
                        aft_emit_text(e,"*(");basic_emit_lvalue(e,var,arrays,ac);
                        aft_emit_text(e,") = ");
                    } else aft_emit_text(e,"%s = ",clean);
                    if(type=='%') aft_emit_text(e,"aft_basic_i16(");
                    else if(type=='&') aft_emit_text(e,"aft_basic_i32(");
                    else if(type=='!') aft_emit_text(e,"(float)(");
                    aft_emit_text(e,"strtod(aft_basic_next_data(),NULL)");
                    if(type=='%'||type=='&'||type=='!') aft_emit_text(e,")");
                    aft_emit_text(e,";\n");
                }
            }
            break;
        }
        case BK_DATA:break;
        case BK_RESTORE:
            aft_emit_indent(e);
            if(n->a[0]) {
                aft_emit_text(e,"aft_basic_restore_line(%d);\n",atoi(n->a));
            } else aft_emit_text(e,"aft_data_at=0;\n");
            break;
        case BK_ERROR:
            aft_emit_indent(e);
            if(_stricmp(n->a,"RAISE")==0)
                aft_emit_text(e,"aft_basic_error(aft_basic_cint("),
                basic_expr(e,n->b,false,arrays,ac),aft_emit_text(e,"));\n");
            else if(_stricmp(aft_trim(n->a),"RESUME NEXT")==0)
                aft_emit_text(e,"aft_error_target=0; aft_error_resume_next=1;\n");
            else if(basic_kw(n->a,"GOTO"))
                aft_emit_text(e,"aft_error_target=%d; aft_error_resume_next=0;\n",
                              atoi(aft_trim(n->a+4)));
            else aft_emit_text(e,"aft_error_target=0; aft_error_resume_next=0;\n");
            break;
        case BK_RESUME:{
            aft_emit_indent(e);
            aft_emit_text(e,"aft_basic_clear_error();\n");
            if(!n->a[0]||_stricmp(n->a,"0")==0) {
                aft_emit_indent(e);
                aft_emit_text(e,"switch (aft_error_resume) {\n");
                e->indent++; basic_emit_resume_cases(e,basic_resume_root,false); e->indent--;
                aft_emit_indent(e);aft_emit_text(e,"default: aft_basic_fatal(\"RESUME without active error\");\n}\n");
            } else if(_stricmp(n->a,"NEXT")==0) {
                aft_emit_indent(e);
                aft_emit_text(e,"switch (aft_error_resume) {\n");
                e->indent++; basic_emit_resume_cases(e,basic_resume_root,true); e->indent--;
                aft_emit_indent(e);aft_emit_text(e,"default: aft_basic_fatal(\"RESUME NEXT without active error\");\n}\n");
            }
            else aft_emit_text(e,"goto aft_line_%d;\n",atoi(n->a));
            int handler_target =
                basic_resume_handler_target(basic_resume_root, n);
            if (handler_target) {
                aft_emit_text(e, "aft_error_skip_%d: ;\n", handler_target);
            }
            break;
        }
        case BK_EXIT:
            aft_emit_indent(e);
            if(basic_active_do_count&&_stricmp(n->a,"DO")==0)
                aft_emit_text(e,"goto aft_exit_do_%d;\n",
                              basic_active_do[basic_active_do_count-1]);
            else if(basic_active_for_count&&_stricmp(n->a,"FOR")==0)
                aft_emit_text(e,"goto aft_exit_for_%d;\n",
                              basic_active_for[basic_active_for_count-1]);
            else if(in_proc && (_stricmp(n->a,"SUB")==0 ||
                                _stricmp(n->a,"FUNCTION")==0)) {
                aft_emit_text(e,"aft_error_target=aft_saved_error_target; aft_error_handling=aft_saved_error_handling; aft_error_resume_next=aft_saved_error_resume_next; ");
                if (basic_active_result[0])
                    aft_emit_text(e,"return aft_result_%s;\n",
                                  basic_active_result);
                else aft_emit_text(e,"return;\n");
            }
            else aft_emit_text(e,"break;\n");
            break;
        default:break;
        }
        if(n->kind!=BK_RESUME &&
           (n->kind!=BK_ERROR || _stricmp(n->a,"RAISE")==0)) {
            aft_emit_indent(e);
            aft_emit_text(e,"if(aft_basic_err&&!aft_error_handling){if(aft_error_resume_next){aft_basic_clear_error();goto aft_resume_%d;}aft_error_resume=%d;aft_basic_erl=%d;aft_error_handling=1;if(!aft_error_target)aft_basic_unhandled();switch(aft_error_target){\n",
                          n->emit_id,
                          n->emit_id,n->label);
            for(int ti=0;ti<tc;ti++){aft_emit_indent(e);aft_emit_text(e,"case %d: goto aft_line_%d;\n",targets[ti],targets[ti]);}
            aft_emit_indent(e);aft_emit_text(e,"default: aft_basic_fatal(\"invalid ON ERROR target\");}}\n");
        }
        aft_emit_text(e,"aft_resume_%d: ;\n",n->emit_id);
    }
}

static bool basic_nodes_have_label(BasicNode *n, int label) {
    for (; n; n=n->next) {
        if (n->label==label) return true;
        if (basic_nodes_have_label(n->body,label) ||
            basic_nodes_have_label(n->otherwise,label)) return true;
    }
    return false;
}

static BasicNode *basic_find_label_node(BasicNode *n, int label) {
    for (;n;n=n->next) {
        if(n->label==label) return n;
        BasicNode *found=basic_find_label_node(n->body,label);
        if(found)return found;
        found=basic_find_label_node(n->otherwise,label);
        if(found)return found;
    }
    return NULL;
}

static int basic_data_list(BasicNode *n, char items[][256], int *count,
                           int limit, int *labels, int label) {
    int inherited=label,last_source=-1;
    for(;n;n=n->next){
        if(n->line!=last_source) {
            inherited=n->label?n->label:0;
            last_source=n->line;
        } else if(n->label) inherited=n->label;
        int here=inherited;
        if(n->kind==BK_DATA){
            char copy[768];basic_copy(copy,sizeof(copy),n->a);char *part=copy;bool q=false;
            for(char*p=part;;p++){
                if(*p=='"')q=!q;
                if((*p==','&&!q)||!*p){char sv=*p;*p='\0';if(*count<limit){basic_copy(items[*count],256,aft_trim(part));labels[*count]=here;(*count)++;}if(!sv)break;part=p+1;}
            }
        }
        basic_data_list(n->body,items,count,limit,labels,here);
    }
    return *count;
}


static void basic_emit_init_dims(Emitter *e, BasicNode *n) {
    for(;n;n=n->next){
        if(n->kind==BK_DIM){
            char copy[768];basic_copy(copy,sizeof(copy),n->a);char*decl=copy;
            while(*decl){
                char*comma=NULL;int dep=0;
                for(char*p=decl;*p;p++){if(*p=='(')dep++;else if(*p==')')dep--;else if(*p==','&&!dep){comma=p;break;}}
                if(comma)*comma='\0';
                const char *as=basic_find_kw(decl,"AS");
                char*op=strchr(decl,'('),*cl=op?strrchr(op,')'):NULL;
                if(op&&as&&op>as)op=cl=NULL;
                if(op&&cl){*op='\0';*cl='\0';char clean[128];bool st;basic_ident(aft_trim(decl),clean,sizeof(clean),&st,NULL);
                    int dims=1;for(char*p=op+1;*p;p++)if(*p==',')dims++;
                    if (basic_find_kw(op+1, "TO")) {
                        aft_emit_text(e,"    aft_basic_array_init_range(&%s,%d,%d",
                                      clean,st?1:0,dims);
                        char dcopy[512]; basic_copy(dcopy, sizeof(dcopy), op+1);
                        char dparts[8][512]; int dc = 0;
                        basic_split_top_level(dcopy, dparts, &dc, 8);
                        for (int di = 0; di < dc; di++) {
                            char *tok = aft_trim(dparts[di]);
                            char *to = (char *)basic_find_kw(tok, "TO");
                            aft_emit_text(e, ", ");
                            if (to) {
                                *to = '\0';
                                aft_emit_text(e, "(double)(");
                                basic_expr(e, aft_trim(tok), false, NULL, 0);
                                aft_emit_text(e, "), (double)(");
                                basic_expr(e, aft_trim(to + 2), false, NULL, 0);
                                aft_emit_text(e, ")");
                            } else {
                                aft_emit_text(e, "(double)aft_basic_option_base, (double)(");
                                basic_expr(e, tok, false, NULL, 0);
                                aft_emit_text(e, ")");
                            }
                        }
                        aft_emit_text(e, ");\n");
                    } else {
                        aft_emit_text(e,"    aft_basic_array_init(&%s,%d,%d, aft_basic_option_base,",
                                      clean,st?1:0,dims);
                        basic_emit_args(e,op+1,NULL,0);
                        aft_emit_text(e,");\n");
                    }
                }
                if(!comma) break;
                decl=comma+1;
            }
        }
        if(n->kind!=BK_SUB&&n->kind!=BK_FUNCTION)basic_emit_init_dims(e,n->body);
    }
}


static const char *basic_c_type(const char *type) {
    if (!strcmp(type,"INTEGER")||!strcmp(type,"%")) return "int16_t";
    if (!strcmp(type,"LONG")||!strcmp(type,"&")) return "int32_t";
    if (!strcmp(type,"SINGLE")||!strcmp(type,"!")) return "float";
    if (!strcmp(type,"DOUBLE")||!strcmp(type,"#")||
        !strcmp(type,"CURRENCY")||!strcmp(type,"DECIMAL")) return "double";
    return NULL;
}

static void basic_emit_udt_types(Emitter *e) {
    for (int i=0;i<basic_udt_count;i++) {
        BasicUdt *u=&basic_udts[i];
        aft_emit_text(e,"typedef struct AFT_BASIC_%s {\n",u->name);
        for (int j=0;j<u->field_count;j++) {
            BasicUdtField *f=&u->fields[j];
            aft_emit_text(e,"    ");
            if (!strcmp(f->type,"STRING"))
                aft_emit_text(e,"char %s[%d]",f->name,f->string_size+1);
            else if (basic_c_type(f->type))
                aft_emit_text(e,"%s %s",basic_c_type(f->type),f->name);
            else
                aft_emit_text(e,"struct AFT_BASIC_%s %s",f->type,f->name);
            for (int d=0;d<f->dimensions;d++)
                aft_emit_text(e,"[%d]",f->bound[d]);
            aft_emit_text(e,";\n");
        }
        aft_emit_text(e,"} AFT_BASIC_%s;\n",u->name);
    }
}

static void basic_emit_udt_codecs(Emitter *e) {
    for(int i=0;i<basic_udt_count;i++)
        aft_emit_text(e,"static size_t aft_basic_encode_%s(unsigned char*,const AFT_BASIC_%s*);static void aft_basic_decode_%s(const unsigned char*,AFT_BASIC_%s*);\n",
                      basic_udts[i].name,basic_udts[i].name,
                      basic_udts[i].name,basic_udts[i].name);
    for(int i=0;i<basic_udt_count;i++){
        BasicUdt*u=&basic_udts[i];
        aft_emit_text(e,"static size_t aft_basic_encode_%s(unsigned char*b,const AFT_BASIC_%s*v){size_t o=0;size_t n;\n",
                      u->name,u->name);
        for(int f=0;f<u->field_count;f++){
            BasicUdtField*x=&u->fields[f];int count=1;
            for(int d=0;d<x->dimensions;d++)count*=x->bound[d];
            if(!x->dimensions)count=1;
            if(count>1){
                aft_emit_text(e,"for(size_t i=0;i<%d;i++){",count);
            }
            if(!strcmp(x->type,"STRING")){
                aft_emit_text(e,"const char*sp=&v->%s%s[0];if(!*sp)sp=\"\";n=strlen(sp);if(n>%d)n=%d;memset(b+o,' ',%d);memcpy(b+o,sp,n);o+=%d;",
                              x->name,count>1?"[i]":"",x->string_size,x->string_size,
                              x->string_size,x->string_size);
            }else if(!strcmp(x->type,"INTEGER")||!strcmp(x->type,"%")){
                aft_emit_text(e,"aft_basic_wrle(b+o,(uint16_t)v->%s%s,2);o+=2;",x->name,count>1?"[i]":"");
            }else if(!strcmp(x->type,"LONG")||!strcmp(x->type,"&")){
                aft_emit_text(e,"aft_basic_wrle(b+o,(uint32_t)v->%s%s,4);o+=4;",x->name,count>1?"[i]":"");
            }else if(!strcmp(x->type,"SINGLE")||!strcmp(x->type,"!")){
                aft_emit_text(e,"{float z=v->%s%s;uint32_t q;memcpy(&q,&z,4);aft_basic_wrle(b+o,q,4);o+=4;}",x->name,count>1?"[i]":"");
            }else if(!strcmp(x->type,"DOUBLE")||!strcmp(x->type,"#")||
                     !strcmp(x->type,"CURRENCY")||!strcmp(x->type,"DECIMAL")){
                aft_emit_text(e,"{uint64_t q;memcpy(&q,&v->%s%s,8);aft_basic_wrle(b+o,q,8);o+=8;}",x->name,count>1?"[i]":"");
            }else{
                aft_emit_text(e,"n=aft_basic_encode_%s(b+o,&v->%s%s);o+=n;",x->type,x->name,count>1?"[i]":"");
            }
            if(count>1)aft_emit_text(e,"}");
        }
        aft_emit_text(e,"return o;}\n");
        aft_emit_text(e,"static void aft_basic_decode_%s(const unsigned char*b,AFT_BASIC_%s*v){size_t o=0; size_t n;\n",
                      u->name,u->name);
        for(int f=0;f<u->field_count;f++){
            BasicUdtField*x=&u->fields[f];int count=1;
            for(int d=0;d<x->dimensions;d++)count*=x->bound[d];
            if(!x->dimensions)count=1;
            if(count>1)aft_emit_text(e,"for(size_t i=0;i<%d;i++){",count);
            if(!strcmp(x->type,"STRING"))
                aft_emit_text(e,"n=%d;v->%s%s[n]=0;memcpy(v->%s%s,b+o,n);while(n&&v->%s%s[n-1]==' ')n--;v->%s%s[n]=0;o+=%d;",
                              x->string_size,x->name,count>1?"[i]":"",
                              x->name,count>1?"[i]":"",x->name,count>1?"[i]":"",
                              x->name,count>1?"[i]":"",x->string_size);
            else if(!strcmp(x->type,"INTEGER")||!strcmp(x->type,"%"))
                aft_emit_text(e,"v->%s%s=(int16_t)aft_basic_rdle(b+o,2);o+=2;",x->name,count>1?"[i]":"");
            else if(!strcmp(x->type,"LONG")||!strcmp(x->type,"&"))
                aft_emit_text(e,"v->%s%s=(int32_t)aft_basic_rdle(b+o,4);o+=4;",x->name,count>1?"[i]":"");
            else if(!strcmp(x->type,"SINGLE")||!strcmp(x->type,"!"))
                aft_emit_text(e,"{uint32_t q=(uint32_t)aft_basic_rdle(b+o,4);memcpy(&v->%s%s,&q,4);o+=4;}",x->name,count>1?"[i]":"");
            else if(!strcmp(x->type,"DOUBLE")||!strcmp(x->type,"#")||
                    !strcmp(x->type,"CURRENCY")||!strcmp(x->type,"DECIMAL"))
                aft_emit_text(e,"{uint64_t q=aft_basic_rdle(b+o,8);memcpy(&v->%s%s,&q,8);o+=8;}",x->name,count>1?"[i]":"");
            else
                aft_emit_text(e,"aft_basic_decode_%s(b+o,&v->%s%s);o+=%zu;",x->type,x->name,count>1?"[i]":"",basic_udt_find(x->type)->codec_size);
            if(count>1)aft_emit_text(e,"}");
        }
        aft_emit_text(e,"}\n");
        aft_emit_text(e,"static void aft_basic_get_%s(int c,long r,AFT_BASIC_%s*v){unsigned char b[%zu];aft_basic_codec_get(c,r,b,sizeof(b));if(!aft_basic_err)aft_basic_decode_%s(b,v);}\n",
                      u->name,u->name,u->codec_size,u->name);
        aft_emit_text(e,"static void aft_basic_put_%s(int c,long r,const AFT_BASIC_%s*v){unsigned char b[%zu]={0};size_t n=aft_basic_encode_%s(b,v);aft_basic_codec_put(c,r,b,n);}\n",
                      u->name,u->name,u->codec_size,u->name);
    }
}

static bool basic_emit_typed_dim(Emitter *e, const char *text) {
    char copy[768]; basic_copy(copy,sizeof(copy),text);
    char parts[32][512]; int count=0;
    if (!basic_split_top_level(copy,parts,&count,32)) return false;
    bool emitted=false;
    for (int i=0;i<count;i++) {
        char *as=(char*)basic_find_kw(parts[i],"AS");
        if (!as) continue;
        *as='\0'; char decl[256]; basic_copy(decl,sizeof(decl),aft_trim(parts[i]));
        char type[128]; basic_type_key(aft_trim(as+2),type,sizeof(type));
        char *star=strchr(type,'*'), *paren=strchr(type,'(');
        int fixed_width=star?atoi(aft_trim(star+1)):0;
        if(star)*star='\0';
        if(paren)*paren='\0';
        aft_trim(type);
        char *op=strchr(decl,'('),*cl=op?strrchr(op,')'):NULL;
        if (op&&cl) { continue; }
        char name[128]; basic_ident(decl,name,sizeof(name),NULL,NULL);
        aft_emit_indent(e);
        const BasicUdt *u=basic_udt_find(type);
        if (u) aft_emit_text(e,"AFT_BASIC_%s %s={0};\n",u->name,name);
        else if (!strcmp(type,"STRING")) {
            int width=fixed_width;
            if(width<1||width>255) width=255;
            aft_emit_text(e,"char %s[%d]=\"\";\n",name,width+1);
        }
        else if (basic_c_type(type)) aft_emit_text(e,"%s %s=0;\n",basic_c_type(type),name);
        else aft_emit_text(e,"double %s=0;\n",name);
        emitted=true;
    }
    return emitted;
}

static const char *basic_param_abi_type(const BasicProcSignature *s,int i,
                                        char *buf,size_t n) {
    if(s->arrays[i]) { snprintf(buf,n,"AftArray *"); return buf; }
    if(s->param_types[i][0]) {
        const BasicUdt *u=basic_udt_find(s->param_types[i]);
        if(u) { snprintf(buf,n,"AFT_BASIC_%s%s",u->name,s->byref[i]?" *":""); return buf; }
        if(!strcmp(s->param_types[i],"STRING"))
            snprintf(buf,n,"%s",s->byref[i]?"char *":"const char *");
        else snprintf(buf,n,"%s%s",basic_c_type(s->param_types[i])?
                      basic_c_type(s->param_types[i]):"double",
                      s->byref[i]?" *":"");
        return buf;
    }
    return NULL;
}

bool aft_transpile_basic_ex(const char *source, bool cpp_output,
                            char *output, size_t output_size,
                            char *diagnostic, size_t diagnostic_size,
                            AftTranslationMetadata *meta) {
    basic_udt_count = 0;
    memset(basic_deftype, 0, sizeof(basic_deftype));
    basic_program_root = NULL;
    basic_resume_root = NULL;
    basic_active_result[0] = '\0';
    basic_active_do_count = 0;
    basic_active_for_count = 0;
    if (!aft_validate_api_buffers(source, output, output_size, diagnostic,
                                  diagnostic_size, meta))
        return false;
    basic_loop_id = 0;
    BasicLine *lines=(BasicLine*)calloc(5000,sizeof(*lines));
    char *storage=NULL;int count=0;
    BasicVarInfo *vars=NULL; char (*data)[256]=NULL;
    int *targets=NULL; BasicVarInfo *shared_vars=NULL;
    if(!lines||!basic_split_lines(source,lines,&count,&storage,diagnostic,diagnostic_size)){basic_free_lines(lines,count);free(storage);return false;}
    for (int i = 0; i < count; i++) {
        char *s = aft_trim(lines[i].text);
        char dt = 0;
        const char *rest = NULL;
        if (_strnicmp(s, "DEFINT ", 7) == 0) { dt = '%'; rest = s + 7; }
        else if (_strnicmp(s, "DEFLNG ", 7) == 0) { dt = '&'; rest = s + 7; }
        else if (_strnicmp(s, "DEFSNG ", 7) == 0) { dt = '!'; rest = s + 7; }
        else if (_strnicmp(s, "DEFDBL ", 7) == 0) { dt = '#'; rest = s + 7; }
        else if (_strnicmp(s, "DEFSTR ", 7) == 0) { dt = '$'; rest = s + 7; }
        if (dt && rest) {
            for (const char *p = rest; *p; p++) {
                if (isalpha((unsigned char)*p)) {
                    int lo = toupper((unsigned char)*p) - 'A';
                    int hi = lo;
                    const char *q = p + 1;
                    while (*q && isspace((unsigned char)*q)) q++;
                    if (*q == '-') {
                        q++;
                        while (*q && isspace((unsigned char)*q)) q++;
                        if (isalpha((unsigned char)*q)) {
                            hi = toupper((unsigned char)*q) - 'A';
                            p = q;
                        }
                    }
                    if (lo > hi) { int t = lo; lo = hi; hi = t; }
                    for (int k = lo; k <= hi && k < 26; k++)
                        basic_deftype[k] = dt;
                }
            }
            free(lines[i].text);
            lines[i].text = aft_strdup("");
        }
    }
    if (!basic_collect_udts(lines,count,diagnostic,diagnostic_size)) {
        int l=1;sscanf(diagnostic,"Line %d",&l);aft_meta_mark(meta,l,1,AFT_CONFIDENCE_MANUAL);
        free(storage);basic_free_lines(lines,count);return false;
    }
    if (!basic_finalize_udts(diagnostic,diagnostic_size)) {
        int l=1;sscanf(diagnostic,"Line %d",&l);aft_meta_mark(meta,l,1,AFT_CONFIDENCE_MANUAL);
        free(storage);basic_free_lines(lines,count);return false;
    }
    int at=0;BasicNode*program=basic_parse_list(lines,count,&at,NULL,NULL,NULL,diagnostic,diagnostic_size);
    if(diagnostic[0]){
        int l=1;sscanf(diagnostic,"Line %d",&l);aft_meta_mark(meta,l,1,AFT_CONFIDENCE_MANUAL);
        bn_free(program);free(storage);basic_free_lines(lines,count);return false;
    }
    basic_program_root=program;
    basic_active_do_count=0;
    basic_active_for_count=0;
    basic_loop_id=0;
    /* Reject syntax whose native semantics have no portable C mapping. */
    for(int i=0;i<count;i++){
        const char*s=lines[i].text;
        const char *category = NULL;
        if (basic_kw(s,"POKE") || basic_kw(s,"PEEK") ||
            basic_kw(s,"OUT") || basic_kw(s,"INP") || basic_kw(s,"WAIT"))
            category = "memory-mapped device/hardware access";
        else if (basic_kw(s,"SHELL"))
            category = "host process invocation";
        else if (basic_kw(s,"KILL") || basic_kw(s,"NAME") ||
                 basic_kw(s,"FILES") || basic_kw(s,"CHDIR") ||
                 basic_kw(s,"MKDIR") || basic_kw(s,"RMDIR"))
            category = "file-management command";
        else if (basic_kw(s,"BLOAD") || basic_kw(s,"BSAVE"))
            category = "native loader command";
        else if (basic_kw(s,"LPRINT") || basic_kw(s,"LPT") ||
                 strstr(s,"LPOS") != NULL)
            category = "printer device";
        else if (basic_kw(s,"SOUND") || basic_kw(s,"PLAY"))
            category = "sound device";
        else if (basic_kw(s,"SCREEN") || basic_kw(s,"DRAW") ||
                 basic_kw(s,"CIRCLE") || basic_kw(s,"PAINT") ||
                 basic_kw(s,"PALETTE") || basic_kw(s,"COLOR") ||
                 basic_kw(s,"CLS") || basic_kw(s,"LOCATE") ||
                 basic_kw(s,"VIEW") || basic_kw(s,"WINDOW"))
            category = "screen/graphics device";
        else if (strstr(s,"INKEY$") != NULL || strstr(s,"STICK") != NULL ||
                 strstr(s,"STRIG") != NULL || basic_kw(s,"KEY"))
            category = "keyboard/input device";
        if (category) {
            snprintf(diagnostic,diagnostic_size,
                     "Line %d: '%s' requires %s support; no vendor device ABI is substituted",
                     lines[i].source_line,s,category);
            aft_meta_mark(meta,lines[i].source_line,1,AFT_CONFIDENCE_MANUAL);
            bn_free(program);free(storage);basic_free_lines(lines,count);return false;
        }
        if(basic_kw(s,"LSET")||basic_kw(s,"RSET")||basic_kw(s,"PLAY")||
           basic_kw(s,"DRAW")||basic_kw(s,"CIRCLE")||basic_kw(s,"SCREEN")||
           basic_kw(s,"COLOR")||basic_kw(s,"SOUND")||basic_kw(s,"POKE")||
           basic_kw(s,"PEEK")||basic_kw(s,"BLOAD")||basic_kw(s,"BSAVE")||
           basic_kw(s,"CLS")||basic_kw(s,"LOCATE")||basic_kw(s,"VIEW")||
           basic_kw(s,"WINDOW")||basic_kw(s,"PALETTE")||basic_kw(s,"PAINT")||
           basic_kw(s,"OUT")||basic_kw(s,"INP")||basic_kw(s,"WAIT")||
           basic_kw(s,"LPRINT")||basic_kw(s,"KEY")||
           basic_kw(s,"SHELL")||basic_kw(s,"KILL")||basic_kw(s,"NAME")||
           basic_kw(s,"FILES")||basic_kw(s,"CHDIR")||basic_kw(s,"MKDIR")||
           basic_kw(s,"RMDIR")||           basic_kw(s,"WIDTH")||
           strstr(s,"INKEY$")!=NULL||strstr(s,"STICK")!=NULL||
           strstr(s,"STRIG")!=NULL||strstr(s,"LPOS")!=NULL||
           false){
            snprintf(diagnostic,diagnostic_size,
                     "Line %d: unsupported BASIC device/vendor ABI '%s'; manual conversion required",
                     lines[i].source_line,s);
            aft_meta_mark(meta,lines[i].source_line,1,AFT_CONFIDENCE_MANUAL);
            bn_free(program);free(storage);basic_free_lines(lines,count);return false;
        }
    }
    for (int i=0; i<count; i++) {
        const char *s=lines[i].text;
        if (basic_kw(s,"CHAIN")) {
            snprintf(diagnostic, diagnostic_size,
                     "Line %d: CHAIN requires a multi-program loader protocol; AFT has no portable program loader ABI",
                     lines[i].source_line);
            aft_meta_mark(meta,lines[i].source_line,1,AFT_CONFIDENCE_MANUAL);
            bn_free(program);free(storage);basic_free_lines(lines,count);return false;
        }
        if (basic_kw(s,"COMMON")) {
            snprintf(diagnostic, diagnostic_size,
                     "Line %d: COMMON requires a cross-program shared-storage ABI and is not portable",
                     lines[i].source_line);
            aft_meta_mark(meta,lines[i].source_line,1,AFT_CONFIDENCE_MANUAL);
            bn_free(program);free(storage);basic_free_lines(lines,count);return false;
        }
        if (basic_kw(s,"DEFTYPE")) {
            snprintf(diagnostic, diagnostic_size,
                     "Line %d: '%s' requires dialect/user-type/link ABI metadata; unsupported by design",
                     lines[i].source_line, s);
            aft_meta_mark(meta,lines[i].source_line,1,AFT_CONFIDENCE_MANUAL);
            bn_free(program);free(storage);basic_free_lines(lines,count);return false;
        }
    }
    basic_proc_count = 0;
    memset(basic_procs, 0, sizeof(basic_procs));
    if (!basic_collect_procs(program, diagnostic, diagnostic_size))
        goto fail;
    if (!basic_validate_declarations(program, diagnostic, diagnostic_size))
        goto fail;
    if (!basic_validate_calls(program, diagnostic, diagnostic_size))
        goto fail;
    if (!basic_validate_io(program, diagnostic, diagnostic_size))
        goto fail;
    BasicArrayInfo arrays[128];int ac=0;basic_collect_dims(program,arrays,&ac);
    if (!basic_validate_dims(program,diagnostic,diagnostic_size)) {
        int l=1;sscanf(diagnostic,"Line %d",&l);
        aft_meta_mark(meta,l,1,AFT_CONFIDENCE_MANUAL);
        bn_free(program);free(storage);basic_free_lines(lines,count);return false;
    }
    if (!basic_validate_arrays(program,arrays,ac,diagnostic,diagnostic_size)) {
        int l=1;sscanf(diagnostic,"Line %d",&l);
        aft_meta_mark(meta,l,1,AFT_CONFIDENCE_MANUAL);
        bn_free(program);free(storage);basic_free_lines(lines,count);return false;
    }
    for (BasicNode *pn=program; pn; pn=pn->next) {
        if (pn->kind != BK_SUB && pn->kind != BK_FUNCTION) continue;
        BasicArrayInfo local_arrays[128]; int local_ac=0;
        basic_collect_dims(pn->body, local_arrays, &local_ac);
        BasicProcSignature local_sig;
        if(basic_parse_proc_signature(pn,&local_sig))
            for(int pi=0;pi<local_sig.param_count;pi++)
                if(local_sig.arrays[pi]&&local_ac<128){
                    BasicArrayInfo *a=&local_arrays[local_ac++];memset(a,0,sizeof(*a));
                    basic_ident(local_sig.params[pi],a->name,sizeof(a->name),
                                &a->string,NULL);a->dims=1;
                }
        if (!basic_validate_arrays(pn->body,local_arrays,local_ac,
                                   diagnostic,diagnostic_size)) {
            goto fail;
        }
    }
    int emit_id = 0;
    basic_assign_emit_ids(program, &emit_id);
    int data_item_count=0,data_bad_line=1;
    if(!basic_count_data_items(program,&data_item_count,&data_bad_line) ||
       data_item_count>512){
        snprintf(diagnostic,diagnostic_size,
                 data_item_count>512?"Line %d: DATA exceeds the 512-item bounded core":
                 "Line %d: malformed quoted DATA item",
                 data_bad_line);
        aft_meta_mark(meta,data_bad_line,1,AFT_CONFIDENCE_MANUAL);
        bn_free(program);free(storage);basic_free_lines(lines,count);return false;
    }
    for(int i=0;i<count;i++)for(int j=i+1;j<count;j++)
        if(lines[i].label>0&&lines[i].label==lines[j].label){
            snprintf(diagnostic,diagnostic_size,"Line %d: duplicate BASIC line %d",lines[j].source_line,lines[j].label);
            aft_meta_mark(meta,lines[j].source_line,1,AFT_CONFIDENCE_MANUAL);
            bn_free(program);free(storage);basic_free_lines(lines,count);return false;
        }
    if(!basic_validate_labels(program,lines,count,diagnostic,diagnostic_size)){
        int l=1;sscanf(diagnostic,"Line %d",&l);aft_meta_mark(meta,l,1,AFT_CONFIDENCE_MANUAL);
        bn_free(program);free(storage);basic_free_lines(lines,count);return false;
    }
    targets = (int *)calloc(512, sizeof(*targets));
    int tc=0;bool gosub=false;
    shared_vars = (BasicVarInfo *)calloc(128, sizeof(*shared_vars));
    int shared_count=0;
    vars=(BasicVarInfo*)calloc(512,sizeof(*vars));int vc=0;
    if (!targets || !shared_vars || !vars) {
        basic_copy(diagnostic,diagnostic_size,"Out of memory collecting BASIC variables");
        goto fail;
    }
    basic_targets(program,targets,&tc,&gosub);
    basic_collect_shared(program, shared_vars, &shared_count);
    basic_collect_vars(program,vars,&vc,true);
    Emitter e;aft_emit_init(&e,output,output_size,cpp_output,meta);
    aft_emit_text(&e,"// Transpiled by AFT from BASIC (verified portable profile)\n");
    for(size_t runtime_part=0;runtime_part<sizeof(basic_runtime)/sizeof(basic_runtime[0]);runtime_part++) aft_emit_text(&e,"%s",basic_runtime[runtime_part]);
    basic_emit_udt_types(&e);
    basic_emit_udt_codecs(&e);
    for (int i=0; i<shared_count; i++) {
        if (shared_vars[i].string)
            aft_emit_text(&e,"static char %s[256]=\"\";\n",shared_vars[i].name);
        else
            aft_emit_text(&e,"static double %s=0;\n",shared_vars[i].name);
    }
    for(int i=0;i<vc;i++){
        if (basic_var_list_contains(shared_vars,shared_count,vars[i].name) ||
            basic_is_typed_dim(vars[i].name,program)) continue;
        if(vars[i].string)aft_emit_text(&e,"static char %s[256]=\"\";\n",vars[i].name);
        else aft_emit_text(&e,"static %s %s=0;\n",
                           vars[i].type=='%'?"int16_t":vars[i].type=='&'?"int32_t":
                           vars[i].type=='!'?"float":"double",vars[i].name);
    }
    for(BasicNode*n=program;n;n=n->next) {
        if(n->kind!=BK_SUB&&n->kind!=BK_FUNCTION)continue;
        char copy[768];basic_copy(copy,sizeof(copy),n->a);char*op=strchr(copy,'('),*cl=op?strrchr(op,')'):NULL;
        if(op&&cl){*op='\0';*cl='\0';}
        char name[128];bool st;basic_ident(aft_trim(copy),name,sizeof(name),&st,NULL);
        if(n->kind==BK_FUNCTION && st)
            aft_emit_text(&e,"static char aft_result_%s[256]=\"\";\n",name);
        aft_emit_text(&e,"static %s %s(",n->kind==BK_FUNCTION?(st?"char *":"double"):"void",name);
        BasicProcSignature signature;
        if (basic_parse_proc_signature(n, &signature)) {
            for (int pi=0; pi<signature.param_count; pi++) {
                char c[128]; bool ps;
                basic_ident(signature.params[pi],c,sizeof(c),&ps,NULL);
                if(pi) aft_emit_text(&e,", ");
                char abi[160];
                if (basic_param_abi_type(&signature,pi,abi,sizeof(abi)))
                    aft_emit_text(&e,"%s aft_arg_%s",abi,c);
                else if (signature.byref[pi])
                    aft_emit_text(&e,"%s *aft_arg_%s", ps ? "char" : "double", c);
                else
                    aft_emit_text(&e,ps?"const char *aft_arg_%s":"double %s",c);
            }
        }
        aft_emit_text(&e,");\n");
    }
    /* Procedure definitions and DEF FN helpers precede main. */
    for(BasicNode*n=program;n;n=n->next){
        if(n->kind==BK_DEF){
            char copy[768];basic_copy(copy,sizeof(copy),n->a);char*eq=strchr(copy,'='),*op=strchr(copy,'('),*cl=op?strchr(op,')'):NULL;
            if(!eq||_strnicmp(copy,"FN",2)!=0){snprintf(diagnostic,diagnostic_size,"Line %d: DEF FN requires FNname(args)=expression",n->line);goto fail;}
            *eq='\0';
            char defname[128]; bool ret_str = false;
            if(op){*op='\0';}
            basic_ident(aft_trim(copy),defname,sizeof(defname),&ret_str,NULL);
            aft_emit_text(&e,"static %s %s(",ret_str?"const char *":"double",defname);
            if(op&&cl){*cl='\0';char*ps=op+1,*part=ps;for(char*p=ps;;p++)if(*p==','||!*p){char sv=*p;*p='\0';char c[128];bool pstr=false;basic_ident(aft_trim(part),c,sizeof(c),&pstr,NULL);if(*part)aft_emit_text(&e,"%s %s%s",pstr?"const char *":"double",c,sv?", ":"");if(!sv)break;part=p+1;}}
            aft_emit_text(&e,"){return ");
            char *rhs = aft_trim(eq+1);
            char *plus = NULL;
            if (ret_str) {
                bool q = false; int dep = 0;
                for (char *p = rhs; *p; p++) {
                    if (*p == '"') q = !q;
                    else if (!q && *p == '(') dep++;
                    else if (!q && *p == ')') dep--;
                    else if (!q && !dep && *p == '+') { plus = p; break; }
                }
            }
            if (ret_str && plus) {
                *plus = '\0';
                aft_emit_text(&e, "aft_basic_concat(");
                basic_expr(&e, aft_trim(rhs), false, arrays, ac);
                aft_emit_text(&e, ", ");
                basic_expr(&e, aft_trim(plus + 1), false, arrays, ac);
                aft_emit_text(&e, ")");
            } else {
                basic_expr(&e,rhs,false,arrays,ac);
            }
            aft_emit_text(&e,";}\n");
        } else if(n->kind==BK_SUB||n->kind==BK_FUNCTION){
            basic_resume_root=n->body;
            char copy[768];basic_copy(copy,sizeof(copy),n->a);char*op=strchr(copy,'('),*cl=op?strrchr(op,')'):NULL;
            if(op&&cl){*op='\0';*cl='\0';}
            char name[128];bool st;basic_ident(aft_trim(copy),name,sizeof(name),&st,NULL);
            aft_emit_text(&e,"static %s %s(",n->kind==BK_FUNCTION?(st?"char *":"double"):"void",name);
            BasicProcSignature signature;
            if (basic_parse_proc_signature(n, &signature)) {
                for (int pi=0; pi<signature.param_count; pi++) {
                    char c[128]; bool ps;
                    basic_ident(signature.params[pi],c,sizeof(c),&ps,NULL);
                    if(pi) aft_emit_text(&e,", ");
                    char abi[160];
                    if (basic_param_abi_type(&signature,pi,abi,sizeof(abi)))
                        aft_emit_text(&e,"%s aft_arg_%s",abi,c);
                    else if (signature.byref[pi])
                        aft_emit_text(&e,"%s *aft_arg_%s", ps ? "char" : "double", c);
                    else
                        aft_emit_text(&e,ps?"const char *aft_arg_%s":"double %s",c);
                }
            }
            aft_emit_text(&e,") {\n");e.indent++;
            aft_emit_indent(&e);
            aft_emit_text(&e,"int aft_saved_error_target=aft_error_target,aft_saved_error_handling=aft_error_handling,aft_saved_error_resume_next=aft_error_resume_next; aft_error_target=0; aft_error_handling=0; aft_error_resume_next=0;\n");
            BasicArrayInfo *proc_arrays = (BasicArrayInfo *)calloc(128, sizeof(*proc_arrays));
            int proc_ac=0;
            BasicVarInfo *locals = (BasicVarInfo *)calloc(256, sizeof(*locals));
            int lc=0;
            if (!proc_arrays || !locals) {
                free(proc_arrays); free(locals);
                basic_copy(diagnostic, diagnostic_size, "Out of memory collecting BASIC procedure variables");
                goto fail;
            }
            basic_collect_dims(n->body,proc_arrays,&proc_ac);
            for(int pi=0;pi<signature.param_count;pi++) if(signature.arrays[pi]&&proc_ac<128){
                BasicArrayInfo *a=&proc_arrays[proc_ac++];
                memset(a,0,sizeof(*a));
                basic_ident(signature.params[pi],a->name,sizeof(a->name),&a->string,NULL);
                a->dims=1;
            }
            basic_collect_vars(n->body,locals,&lc,false);
            basic_active_result[0]='\0';
            if(n->kind==BK_FUNCTION){
                basic_copy(basic_active_result,sizeof(basic_active_result),name);
                if(!st){aft_emit_indent(&e);aft_emit_text(&e,"double aft_result_%s=0;\n",name);}
            }
            {
                char sig[768];basic_copy(sig,sizeof(sig),n->a);
                char *po=strchr(sig,'('),*pc=po?strrchr(po,')'):NULL;
                if(po&&pc){
                        *pc='\0';
                            for(int pi=0;pi<signature.param_count;pi++){
                            char pclean[128];bool pstr=false;
                                basic_ident(signature.params[pi],pclean,sizeof(pclean),&pstr,NULL);
                                if(signature.arrays[pi]){
                                    aft_emit_indent(&e);
                                    aft_emit_text(&e,"#define %s (*aft_arg_%s)\n",pclean,pclean);
                                } else if(basic_udt_find(signature.param_types[pi])) {
                                    if(signature.byref[pi]){
                                        aft_emit_indent(&e);
                                        aft_emit_text(&e,"#define %s (*aft_arg_%s)\n",pclean,pclean);
                                    }
                                } else if(pstr){
                                aft_emit_indent(&e);
                                if (signature.byref[pi])
                                    aft_emit_text(&e,"char *%s=aft_arg_%s;\n",pclean,pclean);
                                else
                                    aft_emit_text(&e,"char %s[256]; aft_basic_setstr(%s,sizeof(%s),aft_arg_%s);\n",pclean,pclean,pclean,pclean);
                            }
                            else {
                                if (signature.byref[pi]) {
                                    aft_emit_indent(&e);
                                    aft_emit_text(&e,"#define %s (*aft_arg_%s)\n", pclean, pclean);
                                }
                            }
                        }
                }
            }
            for(int i=0;i<lc;i++){
                if(n->kind==BK_FUNCTION&&_stricmp(locals[i].name,name)==0)continue;
                if(basic_proc_param(n->a,locals[i].name))continue;
                if(basic_var_list_contains(shared_vars,shared_count,locals[i].name))continue;
                if(basic_var_list_contains(vars,vc,locals[i].name))continue;
                if(basic_is_typed_dim(locals[i].name,n->body))continue;
                aft_emit_indent(&e);if(locals[i].string)aft_emit_text(&e,"char %s[256]=\"\";\n",locals[i].name);else aft_emit_text(&e,"double %s=0;\n",locals[i].name);
            }
            for(int i=0;i<proc_ac;i++){
                bool parameter=false;
                for(int pi=0;pi<signature.param_count;pi++)
                    if(signature.arrays[pi]&&
                       _stricmp(proc_arrays[i].name,signature.params[pi])==0)
                        parameter=true;
                if(!parameter){aft_emit_indent(&e);aft_emit_text(&e,"AftArray %s={0};\n",proc_arrays[i].name);}
            }
            for(BasicNode *tn=n->body;tn;tn=tn->next)
                if(tn->kind==BK_DIM) basic_emit_typed_dim(&e,tn->a);
            basic_emit_init_dims(&e,n->body);
            int local_targets[512],ltc=0;bool lg=false;basic_targets(n->body,local_targets,&ltc,&lg);int rid=0;
            basic_emit_nodes(&e,n->body,cpp_output,proc_arrays,proc_ac,local_targets,ltc,&rid,basic_gosub_count(n->body),true);
            bool external_handlers=false;
            for(int ti=0;ti<ltc;ti++)
                if(!basic_nodes_have_label(n->body,local_targets[ti])) external_handlers=true;
            if(external_handlers) aft_emit_text(&e,"goto aft_proc_done;\n");
            for(int ti=0;ti<ltc;ti++){
                if(basic_nodes_have_label(n->body,local_targets[ti]))continue;
                BasicNode *handler=basic_find_label_node(basic_program_root,
                                                         local_targets[ti]);
                if(!handler)continue;
                BasicNode copies[32];int used=0;
                for(BasicNode *part=handler;part && used<32;part=part->next){
                    copies[used]=*part;
                    copies[used].body=copies[used].otherwise=NULL;
                    copies[used].next=NULL;
                    if(used)copies[used-1].next=&copies[used];
                    used++;
                    if(part->kind==BK_RESUME || part->kind==BK_END)break;
                }
                if(external_handlers) aft_emit_text(&e,"aft_proc_done:\n");
                if(used)
                    basic_emit_nodes(&e,copies,cpp_output,proc_arrays,proc_ac,
                                     local_targets,ltc,&rid,
                                     basic_gosub_count(n->body),true);
            }
            if(n->kind==BK_FUNCTION) {
                aft_emit_text(&e,"aft_error_target=aft_saved_error_target; aft_error_handling=aft_saved_error_handling; aft_error_resume_next=aft_saved_error_resume_next;\n");
                aft_emit_text(&e,"return aft_result_%s;\n",name);
            } else {
                aft_emit_text(&e,"aft_error_target=aft_saved_error_target; aft_error_handling=aft_saved_error_handling; aft_error_resume_next=aft_saved_error_resume_next;\n");
            }
            for (int pi=0; pi<signature.param_count; pi++) {
                char c[128]; bool ps;
                basic_ident(signature.params[pi],c,sizeof(c),&ps,NULL);
                if (signature.byref[pi] || signature.arrays[pi]) {
                    aft_emit_text(&e,"#undef %s\n", c);
                }
            }
            aft_emit_text(&e,"}\n");e.indent--;
            basic_active_result[0]='\0';
            free(proc_arrays); free(locals);
        }
    }
    aft_emit_text(&e,"int main(void) {\n");e.indent++;
    (void)vc;
    for(int i=0;i<ac;i++){aft_emit_indent(&e);aft_emit_text(&e,"AftArray %s={0};\n",arrays[i].name);}
    for(BasicNode *tn=program;tn;tn=tn->next)
        if(tn->kind==BK_DIM) basic_emit_typed_dim(&e,tn->a);
    for(BasicNode*n=program;n;n=n->next)
        if(n->kind==BK_OPTION){
            if(_stricmp(n->a,"BASE 1")==0||_stricmp(n->a,"BASE 0")==0){
                aft_emit_text(&e,"    aft_basic_option_base=%s;\n",n->a+5);
            } else {snprintf(diagnostic,diagnostic_size,"Line %d: OPTION '%s' requires scalar declaration semantics not represented by this portable profile; manual conversion required",n->line,n->a);goto fail;}
        }
    basic_emit_init_dims(&e,program);
    data=(char (*)[256])calloc(512,sizeof(*data));
    int data_labels[512],dc=0;
    if(!data){basic_copy(diagnostic,diagnostic_size,"Out of memory collecting BASIC DATA");goto fail;}
    basic_data_list(program,data,&dc,512,data_labels,0);
    if(dc){
        aft_emit_text(&e,"    static const char *aft_data[] = {");
        for(int i=0;i<dc;i++) {
            char *v=aft_trim(data[i]), tmp[512]; size_t z=0;
            if (*v=='"' && strlen(v)>1 && v[strlen(v)-1]=='"') { v++; v[strlen(v)-1]='\0'; }
            for(const char*p=v;*p&&z+2<sizeof(tmp);p++){if(*p=='"'||*p=='\\')tmp[z++]='\\';tmp[z++]=*p;}tmp[z]='\0';
            aft_emit_text(&e,"%s\"%s\"",i?", ":"",tmp);
        }
        aft_emit_text(&e,"};\n    static const int aft_data_ids[] = {");
        for(int i=0;i<dc;i++)aft_emit_text(&e,"%s%d",i?", ":"",data_labels[i]);
        aft_emit_text(&e,"};\n");
        aft_emit_text(&e,"    aft_data_values=aft_data; aft_data_lines=aft_data_ids; aft_data_count=%d; aft_data_at=0;\n",dc);
    }
    basic_resume_root=program;
    int rid=0,maxret=basic_gosub_count(program);
    basic_emit_nodes(&e,program,false,arrays,ac,targets,tc,&rid,maxret,false);
    e.indent--;aft_emit_text(&e,"    return 0;\n}\n");
    if(e.overflow || e.length>=output_size){snprintf(diagnostic,diagnostic_size,"Generated BASIC C exceeds output buffer");goto fail;}
    free(targets);free(shared_vars);free(data);free(vars);bn_free(program);free(storage);basic_free_lines(lines,count);return true;
fail:
    if(diagnostic[0]){
        int l=1;sscanf(diagnostic,"Line %d",&l);aft_meta_mark(meta,l,1,AFT_CONFIDENCE_MANUAL);
    }
    free(targets);free(shared_vars);free(data);free(vars);bn_free(program);free(storage);basic_free_lines(lines,count);return false;
}

bool aft_transpile_basic(const char *source,bool cpp_output,char *output,size_t output_size,char *diagnostic,size_t diagnostic_size){
    return aft_transpile_basic_ex(source,cpp_output,output,output_size,diagnostic,diagnostic_size,NULL);
}

void aft_collect_basic_diagnostics(const char*source,AftDiagnostics*diagnostics){
    size_t cap = 512 * 1024;
    char *output = (char *)malloc(cap);
    char diag[768]={0};memset(diagnostics,0,sizeof(*diagnostics));
    if (!output) {
        aft_diag_add(diagnostics, AFT_DIAG_ERROR, 1, 1,
                     "Out of memory while validating BASIC.");
        return;
    }
    if(!aft_transpile_basic_ex(source,true,output,cap,diag,sizeof(diag),NULL)){
        int line=1;sscanf(diag,"Line %d:",&line);
        aft_diag_add(diagnostics,AFT_DIAG_ERROR,line,1,diag);
    }
    free(output);
}
