#ifndef CPAP_DSM_CONFIG_H
#define CPAP_DSM_CONFIG_H

/* MSVC 预处理垫片：ssize_t / alloca。必须在所有 libdsm 头文件之前。 */
#include "msvc_compat.h"

#define PACKAGE "libdsm"
#define VERSION "0.4.3"
#define HAVE_STRING_H 1
#define HAVE_STDINT_H 1
#define HAVE_STDLIB_H 1
#define HAVE_INTTYPES_H 1
#define HAVE_SYS_TYPES_H 1
#define HAVE_ARPA_INET_H 1
#define HAVE_SYS_SOCKET_H 1
#define HAVE_UNISTD_H 1
#define HAVE_ICONV 1
#define HAVE_PTHREAD 1
#define HAVE__PIPE 1
#define HAVE_STRUCT_TIMESPEC 1
#define ASN1_ARRAY_TYPE asn1_static_node
#define _FILE_OFFSET_BITS 64
#endif
#define HAVE_SYS_QUEUE_H 1
#define clockid_t int
#define HAVE_ALLOCA_H 1
