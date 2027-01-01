#define _CRT_SECURE_NO_WARNINGS
#include "basic_internal.h"

static bool basic_array_lookup(const BasicArrayInfo *a, int count,
                               const char *name) {
    for (int i = 0; i < count; i++)
        if (_stricmp(a[i].name, name) == 0) return true;
    return false;
}

void basic_collect_dims(BasicNode *n, BasicArrayInfo *arrays, int *count) {
    for (; n; n = n->next) {
        if (n->kind == BK_DIM || n->kind == BK_REDIM) {
            char copy[768], *decl = copy;
            basic_copy(copy, sizeof(copy), n->a);
            while (*decl) {
                char *comma = NULL, *p; int depth = 0;
                for (p = decl; *p; p++) {
                    if (*p == '(') depth++;
                    else if (*p == ')') depth--;
                    else if (*p == ',' && !depth) { comma = p; break; }
                }

                if (comma) *comma = '\0';
                char *as=(char*)basic_find_kw(decl,"AS");
                char *op = strchr(decl, '(');
                if (op && as && op>as) op=NULL;
                if (op) {
                    *op = '\0';
                    bool isstr = false; char clean[128];
                    basic_ident(aft_trim(decl), clean, sizeof(clean), &isstr, NULL);
                    if (*count < 128 && !basic_array_lookup(arrays, *count, clean)) {
                        basic_copy(arrays[*count].name, sizeof(arrays[*count].name),
                                   clean);
                        arrays[*count].string = isstr;
                        arrays[*count].dims = 1;
                        for (char *q = op + 1; *q && *q != ')'; q++)
                            if (*q == ',') arrays[*count].dims++;
                        (*count)++;
                    }
                }

                if (!comma) break;
                decl = comma + 1;
            }
        }
        if (n->kind != BK_SUB && n->kind != BK_FUNCTION)
            basic_collect_dims(n->body, arrays, count);
        basic_collect_dims(n->otherwise, arrays, count);
    }
}


bool basic_validate_dims(BasicNode *n, char *diag, size_t ds) {
    char declared[128][128];
    int declared_count = 0;
    for (; n; n = n->next) {
        if (n->kind == BK_DIM || n->kind == BK_REDIM) {
            char copy[768];
            basic_copy(copy, sizeof(copy), n->a);
            char parts[32][512];
            int pc = 0;
            if (!basic_split_top_level(copy, parts, &pc, 32)) {
                snprintf(diag, ds, "Line %d: malformed or oversized DIM",
                         n->line);
                return false;
            }
            for (int i = 0; i < pc; i++) {
                if (basic_find_kw(parts[i],"AS")) continue;
                char *open = strchr(parts[i], '(');
                char *close = open ? strrchr(open, ')') : NULL;
                if (!open && basic_find_kw(parts[i],"AS")) continue;
                if (!open || !close ||
                    (close[1] && !basic_find_kw(close+1,"AS"))) {
                    snprintf(diag, ds, "Line %d: DIM requires explicit array bounds",
                             n->line);
                    return false;
                }
                char name_text[128];
                size_t nl = (size_t)(open - parts[i]);
                if (nl >= sizeof(name_text)) nl = sizeof(name_text) - 1;
                memcpy(name_text, parts[i], nl);
                name_text[nl] = '\0';
                char clean[128];
                basic_ident(aft_trim(name_text), clean, sizeof(clean), NULL, NULL);
                for (int j = 0; j < declared_count; j++)
                    if (n->kind == BK_DIM &&
                        _stricmp(declared[j], clean) == 0) {
                        snprintf(diag, ds,
                                 "Line %d: duplicate DIM for array '%s'",
                                 n->line, clean);
                        return false;
                    }
                int dims = 1;
                int depth = 0;
                bool quote = false;
                for (char *p = open + 1; p < close; p++) {
                    if (*p == '"') quote = !quote;
                    else if (!quote && *p == '(') depth++;
                    else if (!quote && *p == ')') depth--;
                    else if (!quote && !depth && *p == ',') dims++;
                }
                if (dims < 1 || dims > 8) {
                    snprintf(diag, ds,
                             "Line %d: array '%s' has %d dimensions; bounded limit is 8",
                             n->line, clean, dims);
                    return false;
                }
                if (declared_count < 128)
                    basic_copy(declared[declared_count++], 128, clean);
            }
        }
        if (!basic_validate_dims(n->body, diag, ds) ||
            !basic_validate_dims(n->otherwise, diag, ds))
            return false;
    }
    return true;
}

static void basic_var_add(BasicVarInfo *vars, int *count, const char *name,
                          bool global) {
    const char *as = basic_find_kw(name, "AS");
    if (as || strchr(name, '.')) return;
    char clean[128]; bool str; char type;
    basic_ident(name, clean, sizeof(clean), &str, &type);
    if (strchr(name, '(')) return;
    for (int i = 0; i < *count; i++)
        if (_stricmp(vars[i].name, clean) == 0 && vars[i].global == global)
            return;
    if (*count < 512) {
        BasicVarInfo *v = &vars[(*count)++];
        basic_copy(v->name, sizeof(v->name), clean);
        v->string = str; v->type = type; v->global = global;
    }
}

void basic_collect_vars(BasicNode *n, BasicVarInfo *vars, int *count,
                               bool globals) {
    for (; n; n = n->next) {
        if (n->kind == BK_ASSIGN || n->kind == BK_INPUT ||
            n->kind == BK_FOR)
        {
            char *name=n->a;
            if(n->kind==BK_INPUT&&*name=='#'){name=strchr(name,',');if(name)name++;}
            if(n->kind==BK_INPUT){char*semi=name?strchr(name,';'):NULL;if(semi)name=semi+1;}
            if(name && n->kind==BK_INPUT) {
                char parts[32][512]; int pc=0;
                if(basic_split_top_level(name,parts,&pc,32))
                    for(int i=0;i<pc;i++)
                        basic_var_add(vars,count,aft_trim(parts[i]),globals);
            } else if (name) {
                if (n->kind == BK_ASSIGN && _strnicmp(name, "MID$(", 5) == 0) {
                    char mcopy[512]; basic_copy(mcopy, sizeof(mcopy), name + 5);
                    char *cl = strrchr(mcopy, ')'); if (cl) *cl = '\0';
                    char parts[8][512]; int pc = 0;
                    if (basic_split_top_level(mcopy, parts, &pc, 8) && pc >= 1)
                        basic_var_add(vars, count, aft_trim(parts[0]), globals);
                } else {
                    basic_var_add(vars, count, aft_trim(name), globals);
                }
            }
        }
        if (n->kind == BK_DIM) {
            char copy[768]; basic_copy(copy, sizeof(copy), n->a);
            char parts[32][512]; int pc=0;
            if (basic_split_top_level(copy,parts,&pc,32)) {
                for (int i=0;i<pc;i++) {
                    char *as=(char*)basic_find_kw(parts[i],"AS");
                    if (!as) continue;
                    char declaration[256]; size_t len=(size_t)(as-parts[i]);
                    if (len>=sizeof(declaration)) len=sizeof(declaration)-1;
                    memcpy(declaration,parts[i],len); declaration[len]='\0';
                    if (strchr(declaration,'(')) continue;
                    char var[128],type[128]; basic_ident(declaration,var,sizeof(var),NULL,NULL);
                    basic_type_key(aft_trim(as+2),type,sizeof(type));
                    char *type_args=strpbrk(type,"(*");
                    if(type_args)*type_args='\0';
                    if (*count<512) {
                        BasicVarInfo *v=&vars[(*count)++];
                                basic_copy(v->name,sizeof(v->name),var);
                        basic_copy(v->udt,sizeof(v->udt),basic_udt_find(type)?type:"");
                        v->type=(!strcmp(type,"INTEGER")||!strcmp(type,"LONG")||
                                 !strcmp(type,"SINGLE")||!strcmp(type,"DOUBLE")||
                                 !strcmp(type,"CURRENCY")||!strcmp(type,"DECIMAL"))?
                                (strcmp(type,"INTEGER")==0?'%':
                                strcmp(type,"LONG")==0?'&':strcmp(type,"SINGLE")==0?'!':'#'):'#';
                        v->string=strcmp(type,"STRING")==0;
                        v->string_size=255;
                        v->decimal_scale=basic_kw(as+2,"CURRENCY")?4:0;
                        v->global=globals;
                    }
                }
            }
        }
        if (n->kind == BK_READ) {
            char parts[32][512]; int part_count=0;
            if (basic_split_top_level(n->a,parts,&part_count,32))
                for(int i=0;i<part_count;i++)
                    basic_var_add(vars,count,aft_trim(parts[i]),globals);
        }
        if (n->kind == BK_GET) {
            char copy[512];basic_copy(copy,sizeof(copy),n->a);
            char *one=strchr(copy,','),*two=one?strchr(one+1,','):NULL;
            if(two)basic_var_add(vars,count,aft_trim(two+1),globals);
        }
        if (n->kind == BK_FIELD) {
            char copy[768]; basic_copy(copy, sizeof(copy), n->a);
            char *part = strchr(copy, ',');
            if (part) part++;
            while (part) {
                char *next = strchr(part, ',');
                if (next) *next = '\0';
                char *as = (char *)basic_find_kw(part, "AS");
                if (as) basic_var_add(vars, count, aft_trim(as + 2), globals);
                part = next ? next + 1 : NULL;
            }
        }
        if (n->kind != BK_SUB && n->kind != BK_FUNCTION) {
            basic_collect_vars(n->body, vars, count, globals);
            basic_collect_vars(n->otherwise, vars, count, globals);
        }
    }
}

void basic_collect_shared(BasicNode *n, BasicVarInfo *vars, int *count) {
    for (; n; n = n->next) {
        if (n->kind == BK_RAW && basic_kw(n->a, "SHARED")) {
            char parts[32][512]; int part_count = 0;
            if (basic_split_top_level(aft_trim(n->a + 6), parts, &part_count, 32))
                for (int i = 0; i < part_count; i++)
                    basic_var_add(vars, count, aft_trim(parts[i]), true);
        }
        basic_collect_shared(n->body, vars, count);
        basic_collect_shared(n->otherwise, vars, count);
    }
}


const BasicArrayInfo *basic_array_find(const BasicArrayInfo *arrays,
                                               int count, const char *name,
                                               int *dimensions) {
    char clean[128]; bool str;
    const char *lp = strchr(name, '(');
    char base[128]; basic_copy(base, sizeof(base), name);
    if (lp) base[(size_t)(lp-name)] = '\0';
    basic_ident(base, clean, sizeof(clean), &str, NULL);
    for (int i=0; i<count; i++)
        if (_stricmp(arrays[i].name, clean) == 0) {
            if (dimensions) *dimensions = arrays[i].dims;
            return &arrays[i];
        }
    return NULL;
}


static bool basic_validate_array_reference(const char *text,
                                           const BasicArrayInfo *arrays,
                                           int count, int line,
                                           char *diag, size_t ds) {
    char copy[768];
    basic_copy(copy, sizeof(copy), text);
    bool quote = false;
    for (char *p = copy; *p; p++) {
        if (*p == '"') { quote = !quote; continue; }
        if (quote || !(isalpha((unsigned char)*p) || *p == '_')) continue;
        char *start = p;
        while (basic_identifier_char(*p)) p++;
        char saved = *p;
        if (saved == '(') {
            char close_save[768];
            char name[128];
            size_t name_len = (size_t)(p - start);
            if (name_len >= sizeof(name)) name_len = sizeof(name) - 1;
            memcpy(name, start, name_len);
            name[name_len] = '\0';
            int dims = 0;
            const BasicArrayInfo *array = basic_array_find(
                arrays, count, name, &dims);
            if (!array) {
                if (start > copy && start[-1]=='.') {
                    char *member_close=p+1;int md=1;bool mq=false;
                    for(;*member_close&&md;member_close++){
                        if(*member_close=='"')mq=!mq;
                        else if(!mq&&*member_close=='(')md++;
                        else if(!mq&&*member_close==')')md--;
                    }
                    if(md){snprintf(diag,ds,"Line %d: unterminated UDT member subscript",line);return false;}
                    p=member_close-1;continue;
                }
                static const char *functions[] = {
                    "ABS","SGN","SQR","SIN","COS","TAN","ATN","EXP","LOG",
                    "LOG10","INT","FIX","RND","LEN","ASC","INSTR","VAL",
                    "LEFT$","RIGHT$","MID$","CHR$","STR$","SPACE$",
                    "STRING$","UCASE$","LCASE$","LTRIM$","RTRIM$",
                    "CINT","CLNG","CSNG","CDBL","CSTR$","EOF","LOC","LOF","TAB","SPC"
                };
                bool function = _strnicmp(name, "FN", 2) == 0;
                    if (start > copy && start[-1] == '.') function = true;
                char proc_name[128];
                basic_ident(name, proc_name, sizeof(proc_name), NULL, NULL);
                for (int pi = 0; pi < basic_proc_count && !function; pi++)
                    if (_stricmp(basic_procs[pi].name, proc_name) == 0)
                        function = true;
                for (size_t i = 0; !function &&
                     i < sizeof(functions) / sizeof(functions[0]); i++)
                    function = _stricmp(name, functions[i]) == 0;
                if (!function) {
                    snprintf(diag, ds, "Line %d: array '%s' used before DIM",
                             line, name);
                    return false;
                }
                continue;
            }
            char *close = p + 1;
            int depth = 1;
            bool inner_quote = false;
            for (; *close && depth; close++) {
                if (*close == '"') inner_quote = !inner_quote;
                else if (!inner_quote && *close == '(') depth++;
                else if (!inner_quote && *close == ')') depth--;
            }
            if (depth) {
                snprintf(diag, ds, "Line %d: unterminated array subscript",
                         line);
                return false;
            }
            size_t inside_len = (size_t)(close - p - 2);
            if (inside_len >= sizeof(close_save)) inside_len = sizeof(close_save) - 1;
            memcpy(close_save, p + 1, inside_len);
            close_save[inside_len] = '\0';
            char parts[8][512];
            int pc = 0;
            if (!basic_split_top_level(close_save, parts, &pc, 8) ||
                pc != dims) {
                snprintf(diag, ds,
                         "Line %d: array '%s' requires %d subscripts (got %d)",
                         line, name, dims, pc);
                return false;
            }
            for (int i = 0; i < pc; i++)
                if (!basic_validate_array_reference(parts[i], arrays, count,
                                                    line, diag, ds))
                    return false;
            p = close - 1;
            continue;
        }
        p--;
    }
    return true;
}

bool basic_validate_arrays(BasicNode *n, const BasicArrayInfo *arrays,
                                  int count, char *diag, size_t ds) {
    for (; n; n = n->next) {
        if (n->kind == BK_SUB || n->kind == BK_FUNCTION) continue;
        if (n->kind == BK_ASSIGN || n->kind == BK_INPUT || n->kind == BK_READ ||
            n->kind == BK_PRINT || n->kind == BK_IF || n->kind == BK_FOR ||
            n->kind == BK_WHILE || n->kind == BK_DO || n->kind == BK_DEF) {
            const char *texts[] = {n->a, n->b, n->c, n->d};
            for (size_t i = 0; i < sizeof(texts) / sizeof(texts[0]); i++)
                if (texts[i][0] &&
                    !basic_validate_array_reference(texts[i], arrays, count,
                                                     n->line, diag, ds))
                    return false;
        }
        if(n->kind==BK_SWAP||n->kind==BK_GET||n->kind==BK_PUT||
           n->kind==BK_FIELD){
            if (!basic_validate_array_reference(n->a, arrays, count,
                                                n->line, diag, ds))
                return false;
        }
        if (!basic_validate_arrays(n->body, arrays, count, diag, ds) ||
            !basic_validate_arrays(n->otherwise, arrays, count, diag, ds))
            return false;
    }
    return true;
}

bool basic_label_exists(BasicLine *lines,int count,int label){
    for(int i=0;i<count;i++)if(lines[i].label==label)return true;
    return false;
}

bool basic_validate_labels(BasicNode*n,BasicLine*lines,int count,
                                  char*diag,size_t ds){
    for(;n;n=n->next){
        if(n->kind==BK_GOTO||n->kind==BK_GOSUB){
            int target=atoi(n->a);
            if(!basic_label_exists(lines,count,target)){
                snprintf(diag,ds,"Line %d: jump target %d is not declared",n->line,target);
                return false;
            }
        }
        if(n->kind==BK_ON){
            const char*list=basic_find_kw(n->a,"GOTO");
            if(!list)list=basic_find_kw(n->a,"GOSUB");
            if(!list||!*list){snprintf(diag,ds,"Line %d: ON requires GOTO or GOSUB",n->line);return false;}
            char copy[512];basic_copy(copy,sizeof(copy),list+(_strnicmp(list,"GOSUB",5)==0?5:4));char*part=copy;
            for(char*p=part;;p++)if(*p==','||!*p){char sv=*p;*p='\0';int target=atoi(aft_trim(part));if(!basic_label_exists(lines,count,target)){snprintf(diag,ds,"Line %d: ON target %d is not declared",n->line,target);return false;}if(!sv)break;part=p+1;}
        }
        if(n->kind==BK_ERROR&&basic_kw(n->a,"GOTO")){
            int target=atoi(aft_trim(n->a+4));
            if(target&&!basic_label_exists(lines,count,target)){
                snprintf(diag,ds,"Line %d: ON ERROR target %d is not declared",n->line,target);
                return false;
            }
        }
        if(!basic_validate_labels(n->body,lines,count,diag,ds)||
           !basic_validate_labels(n->otherwise,lines,count,diag,ds))return false;
    }
    return true;
}


void basic_targets(BasicNode *n, int *targets, int *count, bool *gosub) {
    for (; n; n=n->next) {
        if (n->kind == BK_SUB || n->kind == BK_FUNCTION) continue;
        if (n->kind == BK_GOTO || n->kind == BK_GOSUB) {
            int t=atoi(n->a); bool found=false;
            for (int i=0;i<*count;i++) if (targets[i]==t) found=true;
            if (!found && *count<512) targets[(*count)++]=t;
            if (n->kind==BK_GOSUB) *gosub=true;
        }

        if (n->kind == BK_ERROR && basic_kw(n->a, "GOTO")) {
            int t = atoi(aft_trim(n->a + 4)); bool found = false;
            for (int i=0;i<*count;i++) if (targets[i]==t) found=true;
            if (!found && *count<512) targets[(*count)++]=t;
        }
        if (n->kind == BK_ON) {
            char list[512]; const char *g = basic_find_kw(n->a, "GOTO");
            if (!g) g = basic_find_kw(n->a, "GOSUB");
            if (g) {
                basic_copy(list,sizeof(list),aft_trim((char*)g+(_strnicmp(g,"GOSUB",5)==0?5:4)));
                char *part=list;
                for (char *p=list;;p++) if(*p==','||!*p) {
                    char sv=*p;*p='\0';int t=atoi(aft_trim(part));bool found=false;
                    for(int i=0;i<*count;i++)if(targets[i]==t)found=true;
                    if(!found&&*count<512)targets[(*count)++]=t;
                    if(!sv) break;
                    part=p+1;
                }
            }
        }
        basic_targets(n->body,targets,count,gosub);
        basic_targets(n->otherwise,targets,count,gosub);
    }
}

bool basic_proc_param(const char *signature, const char *name) {
    const char *open = strchr(signature, '(');
    const char *close = open ? strrchr(open, ')') : NULL;
    if (!open || !close) return false;
    char params[512];
    size_t n = (size_t)(close - open - 1);
    if (n >= sizeof(params)) n = sizeof(params) - 1;
    memcpy(params, open + 1, n); params[n] = '\0';
    char parts[32][512]; int count = 0;
    if (!basic_split_top_level(params, parts, &count, 32)) return false;
    for (int i = 0; i < count; i++) {
        char *param = aft_trim(parts[i]);
        if (basic_kw(param, "BYVAL")) param = aft_trim(param + 5);
        else if (basic_kw(param, "BYREF")) param = aft_trim(param + 5);
        char *equal = strchr(param, '=');
        if (equal) *equal = '\0';
        char clean[128]; basic_ident(param, clean, sizeof(clean), NULL, NULL);
        if (_stricmp(clean, name) == 0) return true;
    }
    return false;
}

bool basic_parse_proc_signature(const BasicNode *node,
                                       BasicProcSignature *sig) {
    memset(sig, 0, sizeof(*sig));
    sig->node = node;
    char declaration[768]; basic_copy(declaration, sizeof(declaration), node->a);
    char *open = strchr(declaration, '('), *close = open ? strrchr(open, ')') : NULL;
    if (!open || !close) return false;
    *open = '\0'; *close = '\0';
    basic_ident(aft_trim(declaration), sig->name, sizeof(sig->name), NULL, NULL);
    char parts[32][512];
    if (!basic_split_top_level(open + 1, parts, &sig->param_count, 32)) return false;
    if (sig->param_count == 1 && !parts[0][0]) sig->param_count = 0;
    for (int i = 0; i < sig->param_count; i++) {
        char *param = aft_trim(parts[i]);
        bool explicit_byval = false, explicit_byref = false;
        if (basic_kw(param, "BYVAL")) explicit_byval = true, param = aft_trim(param + 5);
        else if (basic_kw(param, "BYREF")) explicit_byref = true, param = aft_trim(param + 5);
        char *equal = strchr(param, '=');
        if (equal) {
            *equal = '\0';
            sig->has_default[i] = true;
            basic_copy(sig->defaults[i], sizeof(sig->defaults[i]), aft_trim(equal + 1));
        }
        char *as=(char*)basic_find_kw(param,"AS");
        if (as) {
            *as='\0';
            basic_type_key(aft_trim(as+2),sig->param_types[i],
                           sizeof(sig->param_types[i]));
        }
        char *par_open=strchr(param,'('),*par_close=par_open?strchr(par_open,')'):NULL;
        if (par_open && par_close && !aft_trim(par_close+1)[0]) {
            sig->arrays[i]=true;
            *par_open='\0';
        }
        sig->byref[i] = explicit_byref || (!explicit_byval &&
                                         !sig->has_default[i] &&
                                         strchr(param, '$') == NULL);
        basic_copy(sig->params[i], sizeof(sig->params[i]), aft_trim(param));
    }
    return true;
}

BasicProcSignature *basic_find_proc_signature(const char *name) {
    static BasicProcSignature signature;
    char clean[128]; basic_ident(name, clean, sizeof(clean), NULL, NULL);
    for (int i = 0; i < basic_proc_count; i++) {
        if (_stricmp(basic_procs[i].name, clean) == 0 &&
            basic_parse_proc_signature(basic_procs[i].node, &signature))
            return &signature;
    }
    return NULL;
}

bool basic_collect_procs(BasicNode *n, char *diag, size_t ds) {
    for (; n; n = n->next) {
        if (n->kind == BK_SUB || n->kind == BK_FUNCTION) {
            char sig[768], *open, *close;
            basic_copy(sig, sizeof(sig), n->a);
            open = strchr(sig, '(');
            close = open ? strrchr(open, ')') : NULL;
            if (!open || !close || aft_trim(close + 1)[0]) {
                snprintf(diag, ds,
                         "Line %d: %s requires a parenthesized parameter list",
                         n->line, n->kind == BK_SUB ? "SUB" : "FUNCTION");
                return false;
            }

            *open = '\0';
            char name[128]; bool str = false;
            basic_ident(aft_trim(sig), name, sizeof(name), &str, NULL);
            if (!*name || strcmp(name, "aft_anon") == 0) {
                snprintf(diag, ds, "Line %d: procedure name is required", n->line);
                return false;
            }
            for (int i = 0; i < basic_proc_count; i++) {
                if (_stricmp(basic_procs[i].name, name) == 0) {
                    snprintf(diag, ds,
                             "Line %d: procedure '%s' overload/duplicate is unsupported; no overload dispatch ABI is generated",
                             n->line, name);
                    return false;
                }
            }
            if (basic_proc_count >= 128) {
                snprintf(diag, ds, "Line %d: procedure count exceeds 128", n->line);
                return false;
            }
            BasicProcInfo *p = &basic_procs[basic_proc_count++];
            basic_copy(p->name, sizeof(p->name), name);
            p->function = n->kind == BK_FUNCTION;
            p->string_result = n->kind == BK_FUNCTION && str;
            p->node = n;
            if (close - open > 1) {
                char params[512];
                size_t len = (size_t)(close - open - 1);
                if (len >= sizeof(params)) len = sizeof(params) - 1;
                memcpy(params, open + 1, len); params[len] = '\0';
                char parts[32][512]; int pc = 0;
                if (!basic_split_top_level(params, parts, &pc, 32)) {
                    snprintf(diag, ds,
                             "Line %d: malformed procedure parameter list", n->line);
                    return false;
                }
                for (int i = 0; i < pc; i++) {
                    char cleaned[128];
                        char *as=(char*)basic_find_kw(parts[i],"AS");
                        char *array_open=strchr(parts[i],'(');
                        if (array_open) {
                            char *array_close=strchr(array_open,')');
                            if (!array_close || (aft_trim(array_close+1)[0] &&
                                (!as || aft_trim(array_close+1)!=as))) {
                                snprintf(diag,ds,
                                         "Line %d: array procedure parameter requires A() [AS type]",
                                         n->line); return false;
                            }
                        } else if (strchr(parts[i],'(')||strchr(parts[i],')')) {
                        snprintf(diag, ds,
                                     "Line %d: procedure array overload ABI requires an explicit AS type descriptor",
                                 n->line);
                        return false;
                    }
                    char *parameter = aft_trim(parts[i]);
                    if (basic_kw(parameter, "BYVAL")) parameter = aft_trim(parameter + 5);
                    else if (basic_kw(parameter, "BYREF")) parameter = aft_trim(parameter + 5);
                    char *equal = strchr(parameter, '=');
                    if (equal) *equal = '\0';
                    if (as) *as='\0';
                    if (array_open) *array_open='\0';
                    basic_ident(parameter, cleaned, sizeof(cleaned), NULL, NULL);
                    for (int j = 0; j < i; j++) {
                        char prior[128];
                        char *prior_text = aft_trim(parts[j]);
                        if (basic_kw(prior_text, "BYVAL")) prior_text = aft_trim(prior_text + 5);
                        else if (basic_kw(prior_text, "BYREF")) prior_text = aft_trim(prior_text + 5);
                        char *prior_equal = strchr(prior_text, '=');
                        if (prior_equal) *prior_equal = '\0';
                        basic_ident(prior_text, prior, sizeof(prior), NULL, NULL);
                        if (_stricmp(cleaned, prior) == 0) {
                            snprintf(diag, ds,
                                     "Line %d: duplicate procedure parameter '%s'",
                                     n->line, cleaned);
                            return false;
                        }
                    }
                }
            }
        }
        if (!basic_collect_procs(n->body, diag, ds) ||
            !basic_collect_procs(n->otherwise, diag, ds))
            return false;
    }
    return true;
}

bool basic_validate_calls(BasicNode *n, char *diag, size_t ds) {
    for (; n; n = n->next) {
        if (n->kind == BK_CALL) {
            char sig[768]; basic_copy(sig, sizeof(sig), n->a);
            char *open = strchr(sig, '(');
            if (open) *open = '\0';
            char name[128]; basic_ident(aft_trim(sig), name, sizeof(name), NULL, NULL);
            bool found = false;
            for (int i = 0; i < basic_proc_count && !found; i++)
                found = _stricmp(basic_procs[i].name, name) == 0 &&
                        !basic_procs[i].function;
            if (!found) {
                snprintf(diag, ds,
                         "Line %d: CALL target '%s' is not a declared SUB",
                         n->line, name);
                return false;
            }
            BasicProcSignature signature;
            const BasicProcInfo *proc = NULL;
            for (int i=0;i<basic_proc_count;i++)
                if (_stricmp(basic_procs[i].name,name)==0) { proc=&basic_procs[i]; break; }
            if (proc && basic_parse_proc_signature(proc->node,&signature)) {
                char original[768]; basic_copy(original,sizeof(original),n->a);
                char *call_open=strchr(original,'('), *call_close=call_open?strrchr(call_open,')'):NULL;
                char actuals[32][512]; int argc=0;
                if (!call_open || !call_close ||
                    (*call_close='\0', !basic_split_top_level(call_open+1,actuals,&argc,32))) {
                    snprintf(diag,ds,"Line %d: malformed CALL argument list",n->line);
                    return false;
                }
                if (argc==1&&!actuals[0][0]) argc=0;
                if (argc>signature.param_count) {
                    snprintf(diag,ds,"Line %d: CALL '%s' has too many arguments",n->line,name);
                    return false;
                }
                for (int i=argc;i<signature.param_count;i++)
                    if (!signature.has_default[i]) {
                        snprintf(diag,ds,"Line %d: CALL '%s' is missing argument %d",n->line,name,i+1);
                        return false;
                    }
            }
        }
        if (!basic_validate_calls(n->body, diag, ds) ||
            !basic_validate_calls(n->otherwise, diag, ds))
            return false;
    }
    return true;
}

bool basic_validate_declarations(BasicNode *n, char *diag, size_t ds) {
    for (; n; n=n->next) {
        if (n->kind == BK_RAW && basic_kw(n->a, "DECLARE")) {
            char text[768]; basic_copy(text,sizeof(text),aft_trim(n->a+7));
            bool function = basic_kw(text,"FUNCTION");
            if (!function && !basic_kw(text,"SUB")) {
                snprintf(diag,ds,"Line %d: DECLARE requires SUB or FUNCTION",n->line);
                return false;
            }
            char *signature = aft_trim(text + (function ? 8 : 3));
            BasicNode temporary = {0};
            temporary.kind=function?BK_FUNCTION:BK_SUB;
            temporary.line=n->line;
            basic_copy(temporary.a,sizeof(temporary.a),signature);
            BasicProcSignature declared, found = {0};
            if (!basic_parse_proc_signature(&temporary,&declared)) {
                snprintf(diag,ds,"Line %d: malformed DECLARE signature",n->line);
                return false;
            }
            bool match = false;
            for (int i=0;i<basic_proc_count;i++) {
                if (_stricmp(basic_procs[i].name,declared.name)==0 &&
                    basic_procs[i].function==function &&
                    basic_parse_proc_signature(basic_procs[i].node,&found) &&
                    found.param_count==declared.param_count) {
                    match=true;
                    for(int p=0;p<declared.param_count;p++)
                        if(found.byref[p]!=declared.byref[p]) match=false;
                    break;
                }
            }
            if (!match) {
                snprintf(diag,ds,"Line %d: DECLARE '%s' has no matching procedure signature",
                         n->line,declared.name);
                return false;
            }
        }
        if (!basic_validate_declarations(n->body,diag,ds) ||
            !basic_validate_declarations(n->otherwise,diag,ds)) return false;
    }
    return true;
}

bool basic_validate_io(BasicNode *n, char *diag, size_t ds) {
    for (; n; n = n->next) {
        if (n->kind == BK_OPEN) {
            char sig[768]; basic_copy(sig, sizeof(sig), n->a);
            char *forp = (char *)basic_find_kw(sig, "FOR");
            char *as = (char *)basic_find_kw(sig, "AS");
            if (!forp || !as) {
                char parts[8][512]; int pc = 0;
                if (basic_split_top_level(sig, parts, &pc, 8) && pc == 3) {
                    char *m = aft_trim(parts[0]);
                    char *ch = aft_trim(parts[1]);
                    char *fn = aft_trim(parts[2]);
                    if (m[0] == '"' && strlen(m) == 3 && m[2] == '"' &&
                        strchr("IOARBiaorb", m[1]) && ch[0] == '#' && ch[1] &&
                        fn[0]) {
                        continue;
                    }
                }
                snprintf(diag, ds,
                         "Line %d: OPEN requires filename FOR INPUT|OUTPUT|APPEND|RANDOM|BINARY AS #channel",
                         n->line);
                return false;
            }
            *forp = '\0'; *as = '\0';
            char *mode = aft_trim(forp + 3);
            char mode_base[64]; basic_copy(mode_base,sizeof(mode_base),mode);
            char *mode_space=strpbrk(mode_base," \t");
            if (mode_space) *mode_space='\0';
            if (_stricmp(mode_base,"INPUT") && _stricmp(mode_base,"OUTPUT") &&
                _stricmp(mode_base,"APPEND") && _stricmp(mode_base,"RANDOM") &&
                _stricmp(mode_base,"BINARY")) {
                snprintf(diag, ds,
                         "Line %d: OPEN mode '%s' is vendor/runtime-specific; manual conversion required",
                         n->line, mode);
                return false;
            }
            if (mode_space && !(_stricmp(mode_base,"RANDOM")==0 &&
                                 basic_find_kw(mode_space+1,"LEN"))) {
                snprintf(diag,ds,
                          "Line %d: OPEN qualifiers require RANDOM LEN=n; access/share/encoding ABIs are unsupported",
                          n->line);
                return false;
            }
            char *channel = aft_trim(as + 2);
            if (*channel != '#' || !channel[1]) {
                snprintf(diag, ds,
                         "Line %d: OPEN requires a #channel after AS", n->line);
                return false;
            }
        } else if (n->kind == BK_FIELD) {
            char sig[768]; basic_copy(sig, sizeof(sig), n->a);
            char *comma = strchr(sig, ',');
            if (sig[0] != '#' || !comma) {
                snprintf(diag, ds,
                         "Line %d: FIELD requires #channel,width AS string-variable",
                         n->line);
                return false;
            }
            char *part = comma + 1;
            for (; part; ) {
                char *next = strchr(part, ',');
                if (next) *next = '\0';
                char *as = (char *)basic_find_kw(part, "AS");
                if (!as) {
                    snprintf(diag, ds,
                             "Line %d: FIELD item '%s' requires AS string-variable",
                             n->line, aft_trim(part));
                    return false;
                }
                *as = '\0';
                char *width = aft_trim(part), *target = aft_trim(as + 2);
                bool str = false; char cleaned[128];
                basic_ident(target, cleaned, sizeof(cleaned), &str, NULL);
                if (!width[0] || !target[0] || !str) {
                    snprintf(diag, ds,
                             "Line %d: FIELD supports bounded string fields only",
                             n->line);
                    return false;
                }
                part = next ? next + 1 : NULL;
            }
        } else if (n->kind == BK_GET || n->kind == BK_PUT) {
            if (n->a[0] != '#' || !strchr(n->a, ',')) {
                snprintf(diag, ds,
                         "Line %d: %s requires #channel,record[,variable]",
                         n->line, n->kind == BK_GET ? "GET" : "PUT");
                return false;
            }
            char arg_copy[512]; basic_copy(arg_copy,sizeof(arg_copy),n->a);
            char *first = strchr(arg_copy, ',');
            char *second = first ? strchr(first + 1, ',') : NULL;
            if (second) {
                bool string_target = false;
                char target_name[128];
                basic_ident(aft_trim(second + 1),target_name,sizeof(target_name),
                            &string_target,NULL);
                if (!string_target) {
                    /* Typed UDT records use the generated little-endian AFT codec. */
                    if(!basic_variable_udt_name(target_name,basic_program_root)){
                        snprintf(diag,ds,
                                 "Line %d: numeric raw record codecs require an explicit portable codec and are unsupported",
                                 n->line);
                        return false;
                    }
                }
            }
        } else if (n->kind == BK_SEEK) {
            char copy[384]; basic_copy(copy,sizeof(copy),n->a);
            if (!strchr(copy,',')) {
                snprintf(diag,ds,"Line %d: SEEK requires #channel,position",n->line);
                return false;
            }
        } else if (n->kind == BK_LOCK || n->kind == BK_UNLOCK) {
            if (n->a[0] != '#') {
                snprintf(diag,ds,"Line %d: %s requires #channel[,first TO last]",
                         n->line,n->kind==BK_LOCK?"LOCK":"UNLOCK");
                return false;
            }
        } else if (n->kind == BK_SWAP && !strchr(n->a, ',')) {
            snprintf(diag, ds, "Line %d: SWAP requires two operands", n->line);
            return false;
        }
        if (!basic_validate_io(n->body, diag, ds) ||
            !basic_validate_io(n->otherwise, diag, ds))
            return false;
    }
    return true;
}


bool basic_count_data_items(BasicNode *n, int *count, int *bad_line) {
    for (; n; n = n->next) {
        if (n->kind == BK_DATA) {
            bool quote = false;
            if (!n->a[0]) { *bad_line=n->line; return false; }
            (*count)++;
            if(*count>512) *bad_line=n->line;
            for (const char *p = n->a; *p; p++) {
                if (*p == '"') {
                    if (quote && p[1] == '"') p++;
                    else quote = !quote;
                } else if (*p == ',' && !quote) {
                    (*count)++;
                    if(*count==513) *bad_line=n->line;
                }
            }
            if (quote) { *bad_line=n->line; return false; }
        }
        if (!basic_count_data_items(n->body,count,bad_line) ||
            !basic_count_data_items(n->otherwise,count,bad_line))
            return false;
    }
    return true;
}
