// Transpiled by AFT from BASIC (verified portable profile)
#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdarg.h>
#include <stdint.h>
#include <limits.h>
#include <ctype.h>
#ifdef _WIN32
#include <io.h>
#include <sys/locking.h>
#else
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#endif
#ifdef _WIN32
#define AFT_FILENO _fileno
#else
#define AFT_FILENO fileno
#endif
typedef struct { int string,bounds[8],lows[8],dim,base; size_t count; void *data; } AftArray;
typedef struct { char *dest; int width; } AftField;
typedef struct { FILE *fp; long record; char mode[32]; AftField fields[16]; int field_count,field_size,record_size; unsigned char record_buffer[4096]; } AftFile;
static int aft_basic_option_base=0,aft_basic_err=0,aft_basic_erl=0,aft_basic_erdev=0,aft_error_target=0,aft_error_resume=0,aft_error_handling=0,aft_error_resume_next=0,aft_basic_col=1; static char aft_basic_erdev_name[64]="";
static AftFile aft_files[17]; static int aft_gosub_stack[64],aft_gosub_sp;
static char aft_sbuf[16][512]; static int aft_sidx;
static void aft_basic_fatal(const char*m);
static const char **aft_data_values; static const int *aft_data_lines; static int aft_data_count,aft_data_at;
static const char*aft_basic_next_data(void){if(aft_data_at>=aft_data_count)aft_basic_fatal("READ past DATA");return aft_data_values[aft_data_at++];}
static void aft_basic_restore_line(int line){for(int i=0;i<aft_data_count;i++)if(aft_data_lines[i]>=line){aft_data_at=i;return;}aft_data_at=aft_data_count;}
static char *aft_scratch(void){char*p=aft_sbuf[aft_sidx++ & 15];p[0]=0;return p;}
static void aft_basic_fatal(const char*m){fprintf(stderr,"BASIC runtime error: %s\n",m);exit(1);}
static void aft_basic_unhandled(void){fprintf(stderr,"BASIC runtime error %d at line %d: unhandled error\n",aft_basic_err,aft_basic_erl);exit(1);}
static void aft_basic_error(int e){aft_basic_err=e;}
static void aft_basic_clear_error(void){aft_basic_err=0;aft_basic_erl=0;aft_error_handling=0;}
static const char*aft_basic_erdev_s(void){return aft_basic_erdev_name;}
static double aft_basic_round(double x){if(x!=x||x>(double)INT64_MAX||x<(double)INT64_MIN)aft_basic_fatal("numeric conversion overflow");int64_t lo=(int64_t)x;double f=x-(double)lo;if(f>0.5)lo++;else if(f< -0.5)lo--;else if(f==0.5&&lo%2)lo++;else if(f== -0.5&&lo%2)lo--;return (double)lo;}
static int16_t aft_basic_i16(double x){double r=aft_basic_round(x);if(r<INT16_MIN||r>INT16_MAX)aft_basic_fatal("integer overflow");return (int16_t)r;}
static int32_t aft_basic_i32(double x){double r=aft_basic_round(x);if(r<INT32_MIN||r>INT32_MAX)aft_basic_fatal("long overflow");return (int32_t)r;}
static int16_t aft_basic_cint(double x){return aft_basic_i16(x);}
static int32_t aft_basic_clng(double x){return aft_basic_i32(x);}
static double aft_basic_sgn(double x){return x<0?-1:x>0;}
static double*aft_basic_byref(double x){static double slots[32];static unsigned at;slots[at&31]=x;return &slots[(at++)&31];}
static double aft_basic_idiv(double a,double b){double aa=aft_basic_round(a),bb=aft_basic_round(b);if(bb==0)aft_basic_fatal("division by zero");return (double)(aft_basic_i32(aa)/aft_basic_i32(bb));}
static double aft_basic_rnd(double x){static uint32_t s=1;if(x<0)s=(uint32_t)(-x);else if(x>0&&s==0)s=1;if(x!=0)s=1664525u*s+1013904223u;return (double)(s/4294967296.0);}
static void aft_basic_setstr(char*d,size_t n,const char*s){size_t l=s?strlen(s):0;if(!n)return;if(l>=n)aft_basic_fatal("string overflow");memcpy(d,s?s:"",l+1);}
static void aft_basic_setfixed(char*d,size_t n,const char*s){size_t l=s?strlen(s):0;if(!n)return;if(l>=n)l=n-1;memcpy(d,s?s:"",l);d[l]=0;}
static double aft_basic_fixed(double x,int scale){double p=pow(10.0,scale),r=x*p;if(r>(double)INT64_MAX||r<(double)INT64_MIN)aft_basic_fatal("fixed-point overflow");return aft_basic_round(r)/p;}
static char*aft_basic_fixed_str(double x,int scale){char*p=aft_scratch();snprintf(p,512,"%.*f",scale,x);return p;}
static char*aft_basic_concat(const char*a,const char*b){size_t al=strlen(a),bl=strlen(b);if(al+bl>=512)aft_basic_fatal("string overflow");char*p=aft_scratch();memcpy(p,a,al);memcpy(p+al,b,bl+1);return p;}
static int aft_basic_len(const char*s){return (int)strlen(s);}
static int aft_basic_asc(const char*s){return s&&*s?(unsigned char)*s:0;}
static int aft_basic_instr(const char*a,const char*b){const char*p=strstr(a,b);return p?(int)(p-a)+1:0;}
static int aft_basic_instr_at(int start,const char*a,const char*b){if(start<1)start=1;if(start>(int)strlen(a))return 0;const char*p=strstr(a+start-1,b);return p?(int)(p-a)+1:0;}
static double aft_basic_val(const char*s){return strtod(s,NULL);}
static char*aft_basic_left(const char*s,int n){char*p=aft_scratch();int l=(int)strlen(s);if(n<0)n=0;if(n>l)n=l;if(n>511)n=511;memcpy(p,s,(size_t)n);p[n]=0;return p;}
static char*aft_basic_right(const char*s,int n){char*p=aft_scratch();int l=(int)strlen(s);if(n<0)n=0;if(n>l)n=l;strcpy(p,s+l-n);return p;}
static char*aft_basic_mid(const char*s,int at){char*p=aft_scratch();if(at<1)at=1;if(at>(int)strlen(s))return p;snprintf(p,512,"%s",s+at-1);return p;}
static char*aft_basic_midn(const char*s,int at,int n){char*p=aft_scratch();int l=(int)strlen(s);if(at<1)at=1;if(at>l||n<=0)return p;snprintf(p,512,"%.*s",n>511?511:n,s+at-1);return p;}
static void aft_basic_mid_assign(char*dst,int at,int n,const char*src){int dl=(int)strlen(dst),sl=src?(int)strlen(src):0;if(at<1)at=1;if(at>dl)return;int avail=dl-(at-1);int count=(n<0||n>avail)?avail:n;if(sl<count)count=sl;if(count>0)memcpy(dst+(at-1),src,(size_t)count);}
static char*aft_basic_chr(int n){char*p=aft_scratch();p[0]=(char)n;p[1]=0;return p;}
static char*aft_basic_str(double n){char*p=aft_scratch();snprintf(p,512,"% g",n);return p;}
static char*aft_basic_space(int n){char*p=aft_scratch();n=n<0?0:n>511?511:n;memset(p,' ',(size_t)n);p[n]=0;return p;}
static char*aft_basic_string(int n,int c){char*p=aft_scratch();n=n<0?0:n>511?511:n;memset(p,c,(size_t)n);p[n]=0;return p;}
static char*aft_basic_string_s(int n,const char*s){return aft_basic_string(n,s&&*s?(unsigned char)*s:0);}
static char*aft_basic_case(const char*s,int upper){char*p=aft_scratch();size_t n=strlen(s),i;if(n>511)n=511;for(i=0;i<n;i++)p[i]=(char)(upper?toupper((unsigned char)s[i]):tolower((unsigned char)s[i]));p[n]=0;return p;}
static char*aft_basic_ucase(const char*s){return aft_basic_case(s,1);} static char*aft_basic_lcase(const char*s){return aft_basic_case(s,0);}
static char*aft_basic_ltrim(const char*s){return (char*)s+strspn(s," \t");}
static char*aft_basic_rtrim(const char*s){char*p=aft_scratch();strncpy(p,s,511);while(strlen(p)&&isspace((unsigned char)p[strlen(p)-1]))p[strlen(p)-1]=0;return p;}
static int aft_basic_strcmp(const char*a,const char*b){return strcmp(a,b);}
static FILE*aft_basic_stream(int c){if(c<0||c>16)return NULL;return c?aft_files[c].fp:stdout;}
static void aft_basic_print_str(int c,const char*s){FILE*f=aft_basic_stream(c);if(!f)aft_basic_error(52);else fprintf(f,"%s",s),aft_basic_col+=(int)strlen(s);}
static void aft_basic_print_num(int c,double n){FILE*f=aft_basic_stream(c);char b[64];snprintf(b,sizeof(b),"%g",n);if(!f)aft_basic_error(52);else fputs(b,f),aft_basic_col+=(int)strlen(b);}
static void aft_basic_write_str(int c,const char*s){FILE*f=aft_basic_stream(c);if(!f)aft_basic_error(52);else fprintf(f,"\"%s\"",s?s:"");}
static void aft_basic_write_num(int c,double n){FILE*f=aft_basic_stream(c);if(!f)aft_basic_error(52);else fprintf(f,"%g",n);}
static void aft_basic_print_nl(int c){FILE*f=aft_basic_stream(c);if(f)fputc('\n',f);aft_basic_col=1;}
static void aft_basic_separator(int c,int comma){FILE*f=aft_basic_stream(c);if(!f)return;if(comma){do fputc(' ',f),aft_basic_col++;while(((aft_basic_col-1)%14)!=0);}}
static void aft_basic_tab(int c,int n){while(aft_basic_col<n){aft_basic_print_str(c," ");}}
static void aft_basic_spc(int c,int n){while(n-->0)aft_basic_print_str(c," ");}
static void aft_basic_prompt(const char*s){fputs(s,stdout);fflush(stdout);}
static void aft_basic_input_num(int c,double*p){FILE*f=aft_basic_stream(c);if(!f)aft_basic_error(52);else if(fscanf(f," %lf",p)!=1)aft_basic_error(62);}
static void aft_basic_line_input(int c,char*s,size_t n){FILE*f=aft_basic_stream(c);if(!f){s[0]=0;aft_basic_error(52);}else if(!fgets(s,(int)n,f)){s[0]=0;aft_basic_error(62);}else s[strcspn(s,"\r\n")]=0;}
static void aft_basic_input_str(int c,char*s,size_t n){FILE*f=aft_basic_stream(c);if(!f){s[0]=0;aft_basic_error(f?62:52);}else if(!fgets(s,(int)n,f)){s[0]=0;aft_basic_error(62);}else s[strcspn(s,"\r\n")]=0;}
static void aft_basic_array_init(AftArray*a,int str,int dims,int base,...){va_list ap;size_t count=1;a->string=str;a->dim=dims;a->base=base;if(dims<1||dims>8)aft_basic_fatal("array rank");va_start(ap,base);for(int i=0;i<dims;i++){double raw=va_arg(ap,double);int ub=aft_basic_i32(raw);if(ub<base){va_end(ap);aft_basic_fatal("array upper bound");}if((size_t)(ub-base+1)>((size_t)-1)/count)aft_basic_fatal("array allocation size");count*=(size_t)(ub-base+1);a->lows[i]=base;a->bounds[i]=ub;}va_end(ap);free(a->data);a->count=count;a->data=calloc(count,str?256:sizeof(double));if(!a->data)aft_basic_fatal("array allocation failed");}
static void aft_basic_array_init_range(AftArray*a,int str,int dims,...){va_list ap;size_t count=1;a->string=str;a->dim=dims;a->base=0;if(dims<1||dims>8)aft_basic_fatal("array rank");va_start(ap,dims);for(int i=0;i<dims;i++){int lb=aft_basic_i32(va_arg(ap,double)),ub=aft_basic_i32(va_arg(ap,double));if(ub<lb){va_end(ap);aft_basic_fatal("array upper bound");}if((size_t)(ub-lb+1)>((size_t)-1)/count)aft_basic_fatal("array allocation size");count*=(size_t)(ub-lb+1);a->lows[i]=lb;a->bounds[i]=ub;}va_end(ap);free(a->data);a->count=count;a->data=calloc(count,str?256:sizeof(double));if(!a->data)aft_basic_fatal("array allocation failed");}
static size_t aft_basic_array_index(AftArray*a,int dims,va_list ap){if(dims!=a->dim)aft_basic_fatal("array rank");size_t ix=0,scale=1;for(int i=0;i<dims;i++){double v=aft_basic_round(va_arg(ap,double));if(v<INT_MIN||v>INT_MAX)aft_basic_fatal("array subscript overflow");int n=(int)v,lb=a->lows[i],span=a->bounds[i]-lb+1;if(n<lb||n>a->bounds[i])aft_basic_fatal("array subscript out of range");ix+=(size_t)(n-lb)*scale;scale*=(size_t)span;}return ix;}
static double aft_basic_array_num(AftArray*a,int dims,...){va_list ap;va_start(ap,dims);size_t i=aft_basic_array_index(a,dims,ap);va_end(ap);return ((double*)a->data)[i];}
static double*aft_basic_array_num_ref(AftArray*a,int dims,...){va_list ap;va_start(ap,dims);size_t i=aft_basic_array_index(a,dims,ap);va_end(ap);return (double*)a->data+i;}
static char*aft_basic_array_str(AftArray*a,int dims,...){va_list ap;va_start(ap,dims);size_t i=aft_basic_array_index(a,dims,ap);va_end(ap);return (char*)a->data+i*256;}
static void aft_basic_array_preserve(AftArray*a,int str,int dims,int base,...){va_list ap;void*old=a->data;size_t old_count=a->count;int old_dim=a->dim,old_lows[8],old_bounds[8];memcpy(old_lows,a->lows,sizeof(old_lows));memcpy(old_bounds,a->bounds,sizeof(old_bounds));size_t count=1;a->string=str;a->dim=dims;a->base=base;va_start(ap,base);for(int i=0;i<dims;i++){int ub=aft_basic_i32(va_arg(ap,double));if(ub<base){va_end(ap);aft_basic_fatal("array upper bound");}count*=(size_t)(ub-base+1);a->lows[i]=base;a->bounds[i]=ub;}va_end(ap);size_t width=(size_t)(str?256:sizeof(double));a->data=calloc(count,width);if(!a->data)aft_basic_fatal("array allocation failed");a->count=count;if(old){if(old_dim==dims){for(size_t ni=0;ni<count;ni++){size_t rem=ni,oi=0,os=1;int valid=1;for(int d=0;d<dims;d++){size_t ns=(size_t)(a->bounds[d]-a->lows[d]+1);int idx=(int)(rem%ns)+a->lows[d];size_t ol=(size_t)(old_bounds[d]-old_lows[d]+1);if(idx<old_lows[d]||idx>old_bounds[d]){valid=0;break;}oi+=(size_t)(idx-old_lows[d])*os;os*=ol;rem/=ns;}if(valid&&oi<old_count)memcpy((char*)a->data+ni*width,(char*)old+oi*width,width);}}else{size_t limit=old_count<count?old_count:count;memcpy(a->data,old,limit*width);}free(old);} }
static void aft_basic_array_preserve_range(AftArray*a,int str,int dims,...){va_list ap;void*old=a->data;size_t old_count=a->count;int old_dim=a->dim,old_lows[8],old_bounds[8];memcpy(old_lows,a->lows,sizeof(old_lows));memcpy(old_bounds,a->bounds,sizeof(old_bounds));size_t count=1;a->string=str;a->dim=dims;a->base=0;va_start(ap,dims);for(int i=0;i<dims;i++){int lb=aft_basic_i32(va_arg(ap,double)),ub=aft_basic_i32(va_arg(ap,double));if(ub<lb){va_end(ap);aft_basic_fatal("array upper bound");}count*=(size_t)(ub-lb+1);a->lows[i]=lb;a->bounds[i]=ub;}va_end(ap);size_t width=(size_t)(str?256:sizeof(double));a->data=calloc(count,width);if(!a->data)aft_basic_fatal("array allocation failed");a->count=count;if(old){if(old_dim==dims){for(size_t ni=0;ni<count;ni++){size_t rem=ni,oi=0,os=1;int valid=1;for(int d=0;d<dims;d++){size_t ns=(size_t)(a->bounds[d]-a->lows[d]+1);int idx=(int)(rem%ns)+a->lows[d];size_t ol=(size_t)(old_bounds[d]-old_lows[d]+1);if(idx<old_lows[d]||idx>old_bounds[d]){valid=0;break;}oi+=(size_t)(idx-old_lows[d])*os;os*=ol;rem/=ns;}if(valid&&oi<old_count)memcpy((char*)a->data+ni*width,(char*)old+oi*width,width);}}else{size_t limit=old_count<count?old_count:count;memcpy(a->data,old,limit*width);}free(old);} }
static void aft_basic_free(AftArray*a){free(a->data);memset(a,0,sizeof(*a));}
static void aft_basic_swap(void*a,void*b,size_t n){unsigned char*aa=(unsigned char*)a,*bb=(unsigned char*)b;while(n--){unsigned char t=*aa;*aa++=*bb;*bb++=t;}}
static void aft_basic_open(int c,const char*n,const char*mode){if(c<1||c>16){aft_basic_error(52);return;}const char*m="r";if(strstr(mode,"OUTPUT"))m="w";else if(strstr(mode,"APPEND"))m="a";else if(strstr(mode,"RANDOM")||strstr(mode,"BINARY"))m="r+b";if(aft_files[c].fp)fclose(aft_files[c].fp);memset(&aft_files[c],0,sizeof(aft_files[c]));aft_files[c].fp=fopen(n,m);if(!aft_files[c].fp&&(strstr(mode,"BINARY")||strstr(mode,"RANDOM")))aft_files[c].fp=fopen(n,"w+b");aft_files[c].record=1;const char*len=strstr(mode,"LEN");if(len){len+=3;while(*len==' '||*len=='=')len++;aft_files[c].record_size=atoi(len);}snprintf(aft_files[c].mode,32,"%s",mode);if(!aft_files[c].fp)aft_basic_error(53);}
static void aft_basic_close(int c){if(c==0){for(int i=1;i<17;i++)aft_basic_close(i);return;}if(c>0&&c<17&&aft_files[c].fp){fclose(aft_files[c].fp);aft_files[c].fp=NULL;}}
static void aft_basic_seek(int c,long p){if(c<1||c>16||!aft_files[c].fp||p<0){aft_basic_error(52);return;}if(fseek(aft_files[c].fp,p,SEEK_SET)){aft_basic_error(64);aft_basic_erdev=c;snprintf(aft_basic_erdev_name,sizeof(aft_basic_erdev_name),"#%d",c);return;}aft_files[c].record=p+1;}
static void aft_basic_lock(int c,long first,long last,int acquire){AftFile*a=c>0&&c<17?&aft_files[c]:NULL;if(!a||!a->fp){aft_basic_error(52);return;}if(first<0||last<first&&last>=0){aft_basic_error(5);return;}fflush(a->fp);int fd=AFT_FILENO(a->fp);long length=last<0?1:last-first+1;
#ifdef _WIN32
if(fseek(a->fp,first,SEEK_SET)||_locking(fd,acquire?_LK_LOCK:_LK_UNLCK,length)){aft_basic_error(70);aft_basic_erdev=c;}
#else
struct flock f={0};f.l_type=acquire?F_WRLCK:F_UNLCK;f.l_whence=SEEK_SET;f.l_start=first;f.l_len=length;if(fcntl(fd,acquire?F_SETLKW:F_SETLK,&f)){aft_basic_error(70);aft_basic_erdev=c;}
#endif
if(aft_basic_err)snprintf(aft_basic_erdev_name,sizeof(aft_basic_erdev_name),"#%d",c);}
static int aft_basic_eof(int c){FILE*f=aft_basic_stream(c);if(!f)return -1;return feof(f);}
static long aft_basic_loc(int c){FILE*f=aft_basic_stream(c);return f?(aft_files[c].record):0;}
static long aft_basic_lof(int c){FILE*f=aft_basic_stream(c);if(!f)return 0;long p=ftell(f);fseek(f,0,SEEK_END);long n=ftell(f);fseek(f,p,SEEK_SET);return n;}
static void aft_basic_field(int c,int w,char*d){AftFile*a=c>0&&c<17?&aft_files[c]:NULL;if(!a||w<1||w>4096-a->field_size||a->field_count>=16){aft_basic_error(52);return;}if(strstr(a->mode,"LEN")&&a->field_size+w>a->record_size)aft_basic_error(52);if(aft_basic_err)return;a->fields[a->field_count].dest=d;a->fields[a->field_count++].width=w;a->field_size+=w;if(!strstr(a->mode,"LEN"))a->record_size=a->field_size;}
static void aft_basic_get(int c,long r,void*p,size_t n){FILE*f=aft_basic_stream(c);if(!f){aft_basic_error(52);return;}AftFile*a=&aft_files[c];if(!p||!n){p=a->record_buffer;n=(size_t)a->record_size;if(!n){aft_basic_error(52);return;}}if(r<1)r=a->record;r=r<1?1:r;if(fseek(f,(r-1)*(long)n,SEEK_SET)||fread(p,n,1,f)!=1){aft_basic_error(63);return;}a->record=r+1;if(n==(size_t)a->record_size&&p==a->record_buffer){size_t o=0;for(int i=0;i<a->field_count;i++){size_t w=(size_t)a->fields[i].width,l=w>255?255:w;memcpy(a->fields[i].dest,a->record_buffer+o,l);a->fields[i].dest[l]=0;o+=w;}}}
static void aft_basic_put(int c,long r,const void*p,size_t n){FILE*f=aft_basic_stream(c);if(!f){aft_basic_error(52);return;}AftFile*a=&aft_files[c];if(!p||!n){p=a->record_buffer;n=(size_t)a->record_size;if(!n){aft_basic_error(52);return;}memset(a->record_buffer,' ',n);size_t o=0;for(int i=0;i<a->field_count;i++){size_t w=(size_t)a->fields[i].width,l=strlen(a->fields[i].dest);if(l>w)l=w;memcpy(a->record_buffer+o,a->fields[i].dest,l);o+=w;}}if(r<1)r=a->record;r=r<1?1:r;if(fseek(f,(r-1)*(long)n,SEEK_SET)||fwrite(p,n,1,f)!=1){aft_basic_error(63);return;}fflush(f);a->record=r+1;}
static void aft_basic_codec_get(int c,long r,unsigned char*b,size_t n){FILE*f=aft_basic_stream(c);if(!f||c<1||c>16){aft_basic_error(52);return;}AftFile*a=&aft_files[c];if(!a->record_size)a->record_size=(int)n;if((size_t)a->record_size<n){aft_basic_error(63);return;}memset(b,0,n);if(r<1)r=a->record;if(fseek(f,(r-1)*(long)a->record_size,SEEK_SET)||fread(b,n,1,f)!=1){aft_basic_error(63);return;}a->record=r+1;}
static void aft_basic_codec_put(int c,long r,const unsigned char*b,size_t n){FILE*f=aft_basic_stream(c);if(!f||c<1||c>16){aft_basic_error(52);return;}AftFile*a=&aft_files[c];if(!a->record_size)a->record_size=(int)n;if((size_t)a->record_size<n){aft_basic_error(63);return;}if(r<1)r=a->record;if(fseek(f,(r-1)*(long)a->record_size,SEEK_SET)||fwrite(b,n,1,f)!=(size_t)1){aft_basic_error(63);return;}if(fflush(f)){aft_basic_error(64);return;}a->record=r+1;}
static uint64_t aft_basic_rdle(const unsigned char*p,int n){uint64_t v=0;for(int i=0;i<n;i++)v|=(uint64_t)p[i]<<(8*i);return v;}
static void aft_basic_wrle(unsigned char*p,uint64_t v,int n){for(int i=0;i<n;i++)p[i]=(unsigned char)(v>>(8*i));}
static void aft_basic_print_using(int channel,const char*fmt,int newline,...){va_list ap;va_start(ap,newline);FILE*f=aft_basic_stream(channel);if(!f){aft_basic_error(52);va_end(ap);return;}const char*p=fmt;while(*p){if(strchr("#$*+-,.^",*p)&&(*p!='-'||p[1]=='#'||p>fmt)){const char*begin=p;int dec=0,seen=0,exp=0,leading=0,positive=0,trailing=0;while(*p&&strchr("#$*+-,.^",*p)){if(*p=='.')seen=1;else if(*p=='^')exp++;else if(seen&&*p=='#')dec++;if(*p=='+'&&p==begin)positive=1;if(*p=='+'&&p>begin&&p[1]==' ')trailing=1;if(*p=='-'&&p==begin+1)trailing=-1;if(*p=='$'&&p[1]=='$'){leading=1;p++;}if(*p=='*'&&p[1]=='*')leading=2;p++;}int width=(int)(p-begin);double v=va_arg(ap,double);char b[192],number[160];if(exp>=4)snprintf(number,sizeof(number),"%.*E",dec,v);else snprintf(number,sizeof(number),"%.*f",dec,v);if(leading==1){char*digits=number;while(*digits==' ')digits++;snprintf(b,sizeof(b),"$ %s%s",digits,trailing>0?(v<0?"-":"+"):"");}else{snprintf(b,sizeof(b),"%s%.*f%s",positive&&v>=0?"+":"",dec,v,trailing>0?(v<0?"-":"+"):(trailing<0?(v<0?"-":"+"):""));int pad=width-(int)strlen(b);if(pad>0){memmove(b+pad,b,strlen(b)+1);memset(b,leading==2?'*':' ',pad);}}if((int)strlen(b)>width&&leading!=1){memset(b,'*',width);b[width]=0;}for(int i=0;b[i];i++)fputc(b[i],f);}else if(*p=='!'){const char*s=va_arg(ap,const char*);fputc(s&&*s?s[0]:' ',f);p++;}else if(*p=='&'){const char*s=va_arg(ap,const char*);fputs(s?s:"",f);p++;}else if(*p=='\\'){int doubled=p[1]=='\\';if(doubled)p++;const char*q=strchr(p+1,'\\');if(!q){fputc(*p++,f);continue;}int n=(int)(q-(p+1));const char*s=va_arg(ap,const char*);if(doubled){size_t l=strlen(s?s:"");for(size_t i=0;i<l;i++){if(i)fputc(' ',f);fputc((s?s:"")[i],f);}}else for(int i=0;i<n;i++)fputc(i<(int)strlen(s?s:"")?(s?s:"")[i]:' ',f);p=q+1;if(*p=='\\')p++;}else fputc(*p++,f);}va_end(ap);if(newline)fputc('\n',f);}
static double S=0;
int main(void) {
        AftArray A={0};
    aft_basic_array_init(&A,0,1, aft_basic_option_base,(double)(3));
aft_exec_1:
        if (!aft_error_handling) aft_basic_erl=20;
        if(aft_basic_err&&!aft_error_handling){if(aft_error_resume_next){aft_basic_clear_error();goto aft_resume_1;}aft_error_resume=1;aft_basic_erl=20;aft_error_handling=1;if(!aft_error_target)aft_basic_unhandled();switch(aft_error_target){
        default: aft_basic_fatal("invalid ON ERROR target");}}
aft_resume_1: ;
aft_exec_2:
        if (!aft_error_handling) aft_basic_erl=30;
        *(aft_basic_array_num_ref(&A,1,(double)(1))) = 4;
        if(aft_basic_err&&!aft_error_handling){if(aft_error_resume_next){aft_basic_clear_error();goto aft_resume_2;}aft_error_resume=2;aft_basic_erl=30;aft_error_handling=1;if(!aft_error_target)aft_basic_unhandled();switch(aft_error_target){
        default: aft_basic_fatal("invalid ON ERROR target");}}
aft_resume_2: ;
aft_exec_3:
        if (!aft_error_handling) aft_basic_erl=3;
        *(aft_basic_array_num_ref(&A,1,(double)(2))) = 5;
        if(aft_basic_err&&!aft_error_handling){if(aft_error_resume_next){aft_basic_clear_error();goto aft_resume_3;}aft_error_resume=3;aft_basic_erl=0;aft_error_handling=1;if(!aft_error_target)aft_basic_unhandled();switch(aft_error_target){
        default: aft_basic_fatal("invalid ON ERROR target");}}
aft_resume_3: ;
aft_exec_4:
        if (!aft_error_handling) aft_basic_erl=40;
        *&S = aft_basic_array_num(&A,1,(double)(1)) + aft_basic_array_num(&A,1,(double)(2));
        if(aft_basic_err&&!aft_error_handling){if(aft_error_resume_next){aft_basic_clear_error();goto aft_resume_4;}aft_error_resume=4;aft_basic_erl=40;aft_error_handling=1;if(!aft_error_target)aft_basic_unhandled();switch(aft_error_target){
        default: aft_basic_fatal("invalid ON ERROR target");}}
aft_resume_4: ;
aft_exec_5:
        if (!aft_error_handling) aft_basic_erl=50;
        aft_basic_print_str(0,"RES=");
        aft_basic_separator(0,0);
        aft_basic_print_num(0,S);
        aft_basic_print_nl(0);
        if(aft_basic_err&&!aft_error_handling){if(aft_error_resume_next){aft_basic_clear_error();goto aft_resume_5;}aft_error_resume=5;aft_basic_erl=50;aft_error_handling=1;if(!aft_error_target)aft_basic_unhandled();switch(aft_error_target){
        default: aft_basic_fatal("invalid ON ERROR target");}}
aft_resume_5: ;
aft_exec_6:
        if (!aft_error_handling) aft_basic_erl=60;
        return 0;
        if(aft_basic_err&&!aft_error_handling){if(aft_error_resume_next){aft_basic_clear_error();goto aft_resume_6;}aft_error_resume=6;aft_basic_erl=60;aft_error_handling=1;if(!aft_error_target)aft_basic_unhandled();switch(aft_error_target){
        default: aft_basic_fatal("invalid ON ERROR target");}}
aft_resume_6: ;
    return 0;
}
