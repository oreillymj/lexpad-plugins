// XML Tools for Notepad++ for Linux: XML schema selection (GTK), same interface as upstream's CSelectFileDlg.
#pragma once
#include "StdAfx.h"

class CSelectFileDlg {
public:
	enum { IDD = 0 };
	CSelectFileDlg() : m_sRootElemenSample(L"Please select a XML schema file") {}
	CStringW m_sSelectedFilename;
	CStringW m_sValidationNamespace;
	CStringW m_sRootElementName;
	CStringW m_sRootElemenSample;
	INT_PTR DoModal();   // IDOK or IDCANCEL
};
