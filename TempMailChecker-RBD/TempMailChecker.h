#pragma once

#ifndef __AFXWIN_H__
#error "включить pch.h или framework.h до включения этого файла"
#endif

#include "resource.h"

class CTempMailCheckerApp : public CWinApp
{
public:
    CTempMailCheckerApp();

public:
    virtual BOOL InitInstance();

    DECLARE_MESSAGE_MAP()
};

extern CTempMailCheckerApp theApp;
