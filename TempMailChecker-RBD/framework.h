#pragma once

#ifndef VC_EXTRALEAN
#define VC_EXTRALEAN
#endif

#include "targetver.h"

#define _ATL_CSTRING_EXPLICIT_CONSTRUCTORS
#define _AFX_ALL_WARNINGS

#include <afxwin.h>
#include <afxext.h>
#include <afxdisp.h>

#ifndef _AFX_NO_OLE_SUPPORT
#include <afxdtctl.h>
#endif
#ifndef _AFX_NO_AFXCMN_SUPPORT
#include <afxcmn.h>
#endif

#include <afxdialogex.h>
#include <afxdb.h>

// Стандартная библиотека C++
#include <string>
#include <vector>
#include <unordered_set>
#include <fstream>
#include <sstream>
#include <iomanip>
#include <algorithm>

// API Ред Базы Данных и криптография Windows
#include <ibase.h>
#include <wincrypt.h>
#pragma comment(lib, "advapi32.lib")
