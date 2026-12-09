#pragma once
#include "msvc_compat.h"
#include <io.h>
#include <process.h>
#include <windows.h>
#define close _close
#define read _read
#define write _write
#define getpid _getpid
#define sleep(x) Sleep((x) * 1000)
#define usleep(x) Sleep((x) / 1000)
