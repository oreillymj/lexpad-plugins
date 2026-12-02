// XML Tools for Notepad++ for Linux: XmlWrapperInterface implemented with libxml2 + libxslt,
// replacing the MSXML wrapper (same capabilities: syntax check, DTD/XSD validation, XPath
// evaluation, XSL transformation; errors with line/column positions).
// The text handed to the wrapper is the editor's buffer, which is always UTF-8 here.
#pragma once

#include "StdAfx.h"
#include "XmlWrapperInterface.h"
#include <string>
#include <vector>

class LibXml2Wrapper : public XmlWrapperInterface {
public:
	LibXml2Wrapper(const char* xml, size_t size);
	~LibXml2Wrapper();

	int getCapabilities() override;
	bool checkSyntax() override;
	bool checkValidity(std::wstring schemaFilename = L"", std::wstring validationNamespace = L"") override;
	std::vector<XPathResultEntryType> xpathEvaluate(std::wstring xpath, std::wstring ns = L"") override;
	bool xslTransform(std::wstring xslfile, XSLTransformResultType* out, std::wstring options = L"", UniMode srcEncoding = UniMode::uniEnd) override;

	// Positioned error (line/column from libxml2, 1-based) -> errors vector
	void addError(int line, int column, const std::string& message);
	void addError(const std::wstring& message);

private:
	std::string m_xml;       // UTF-8 text
	std::string m_url;       // document path (base for relative DTD/schema/stylesheet references)

	size_t fileposOf(int line, int column) const;
};
