#include "iconv.h"
#include <windows.h>
#include <string.h>
#include <stdlib.h>
struct cd_st { int to_utf8; };
iconv_t iconv_open(const char *tocode, const char *fromcode)
{
    struct cd_st *cd = (struct cd_st *)malloc(sizeof(*cd));
    if (!cd) return (iconv_t)-1;
    int from_utf8 = (strstr(fromcode, "UTF-8") || strstr(fromcode, "utf-8")) != NULL;
    int to_utf8 = (strstr(tocode, "UTF-8") || strstr(tocode, "utf-8")) != NULL;
    cd->to_utf8 = to_utf8 && !from_utf8;
    if (!cd->to_utf8 && !from_utf8) { free(cd); return (iconv_t)-1; }
    return (iconv_t)cd;
}
size_t iconv(iconv_t cdv, char **inbuf, size_t *inbytesleft, char **outbuf, size_t *outbytesleft)
{
    struct cd_st *cd = (struct cd_st *)cdv;
    if (!inbuf || !*inbuf || !outbuf || !*outbuf) return 0;
    if (cd->to_utf8) {
        int wlen = MultiByteToWideChar(CP_UTF8, 0, *inbuf, (int)*inbytesleft, NULL, 0);
        if (wlen <= 0) return (size_t)-1;
        int need = wlen * 2;
        if ((size_t)need > *outbytesleft) return (size_t)-1;
        MultiByteToWideChar(CP_UTF8, 0, *inbuf, (int)*inbytesleft, (wchar_t *)*outbuf, wlen);
        *inbuf += *inbytesleft; *inbytesleft = 0;
        *outbuf += need; *outbytesleft -= need;
        return need;
    }
    int len = WideCharToMultiByte(CP_UTF8, 0, (const wchar_t *)*inbuf, (int)(*inbytesleft / 2), NULL, 0, NULL, NULL);
    if (len <= 0) return (size_t)-1;
    if ((size_t)len > *outbytesleft) return (size_t)-1;
    WideCharToMultiByte(CP_UTF8, 0, (const wchar_t *)*inbuf, (int)(*inbytesleft / 2), *outbuf, len, NULL, NULL);
    *inbuf += *inbytesleft; *inbytesleft = 0;
    *outbuf += len; *outbytesleft -= len;
    return len;
}
int iconv_close(iconv_t cd) { free(cd); return 0; }
