// XML Tools for Notepad++ for Linux: libxml2/libxslt implementation of XmlWrapperInterface.
// It follows the behaviour of upstream's MSXMLWrapper.cpp (by Nicolas Crittin, GPL-3.0-or-later):
// same messages, the same handling of an active document that is itself the XSL stylesheet, the
// same "name=value name2='value 2'" XSLT parameter syntax and the same XPath result columns.
#include "StdAfx.h"
#include "LibXml2Wrapper.h"
#include "Config.h"
#include "Report.h"

#include <libxml/parser.h>
#include <libxml/tree.h>
#include <libxml/xpath.h>
#include <libxml/xpathInternals.h>
#include <libxml/xmlschemas.h>
#include <libxml/uri.h>
#include <libxslt/xslt.h>
#include <libxslt/xsltInternals.h>
#include <libxslt/transform.h>
#include <libxslt/xsltutils.h>
#include <libxslt/variables.h>

#include <cstdarg>
#include <memory>

extern NppData nppData;

namespace {

const char* XSI_NS = "http://www.w3.org/2001/XMLSchema-instance";
const char* XSL_NS = "http://www.w3.org/1999/XSL/Transform";

std::wstring W(const char* s) { return Report::utf8ToUcs2(s ? s : ""); }
std::wstring W(const xmlChar* s) { return W(reinterpret_cast<const char*>(s)); }
std::string U(const std::wstring& s) { return Report::ucs2ToUtf8(s); }
const xmlChar* X(const std::string& s) { return reinterpret_cast<const xmlChar*>(s.c_str()); }

std::string trimNl(std::string s)
{
	while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ')) s.pop_back();
	return s;
}

// Structured error handler shared by the parser, the XPath context and schema contexts
void onError(void* data, const xmlError* err)
{
	if (!err || err->level == XML_ERR_WARNING || err->level == XML_ERR_NONE) return;
	auto* w = static_cast<LibXml2Wrapper*>(data);
	std::string msg = trimNl(err->message ? err->message : "Unknown error");
	if (err->str1 && err->domain == XML_FROM_XPATH) msg += std::string(": ") + err->str1;
	w->addError(err->line, err->int2, msg);
}

// Generic (printf-style) error callback used by libxslt: messages are accumulated and split per line
struct TextErrors {
	std::string text;
	static void cb(void* ctx, const char* fmt, ...)
	{
		auto* t = static_cast<TextErrors*>(ctx);
		va_list a;
		va_start(a, fmt);
		gchar* s = g_strdup_vprintf(fmt, a);
		va_end(a);
		t->text += s ? s : "";
		g_free(s);
	}
	void flushTo(LibXml2Wrapper* w)
	{
		gchar** lines = g_strsplit(text.c_str(), "\n", -1);
		for (gchar** l = lines; *l; ++l) {
			std::string s = trimNl(*l);
			if (!s.empty()) w->addError(0, 0, s);
		}
		g_strfreev(lines);
		text.clear();
	}
};

struct DocDeleter { void operator()(xmlDoc* d) const { if (d) xmlFreeDoc(d); } };
typedef std::unique_ptr<xmlDoc, DocDeleter> DocPtr;

int parseOptions(bool forValidation)
{
	int opt = XML_PARSE_NONET;
	if (config.doAllowHuge) opt |= XML_PARSE_HUGE;
	if (forValidation) opt |= XML_PARSE_DTDLOAD | XML_PARSE_DTDATTR;   // MSXML: resolveExternals for validation
	if (!config.doPreventXXE) opt |= XML_PARSE_DTDLOAD | XML_PARSE_NOENT;
	return opt;
}

// Parses UTF-8 text (the editor's buffer; any encoding declaration is overridden)
DocPtr parseText(LibXml2Wrapper* w, const std::string& text, const std::string& url, int options, bool* valid = nullptr)
{
	xmlParserCtxtPtr ctxt = xmlNewParserCtxt();
	if (!ctxt) return DocPtr();
	xmlCtxtSetErrorHandler(ctxt, onError, w);
	xmlDocPtr doc = xmlCtxtReadMemory(ctxt, text.data(), static_cast<int>(text.size()),
			url.empty() ? nullptr : url.c_str(), "UTF-8", options);
	if (valid) *valid = doc && ctxt->valid;
	if (doc && !ctxt->wellFormed) { xmlFreeDoc(doc); doc = nullptr; }
	xmlFreeParserCtxt(ctxt);
	return DocPtr(doc);
}

DocPtr parseFile(LibXml2Wrapper* w, const std::string& path, int options)
{
	xmlParserCtxtPtr ctxt = xmlNewParserCtxt();
	if (!ctxt) return DocPtr();
	xmlCtxtSetErrorHandler(ctxt, onError, w);
	xmlDocPtr doc = xmlCtxtReadFile(ctxt, path.c_str(), nullptr, options);
	if (doc && !ctxt->wellFormed) { xmlFreeDoc(doc); doc = nullptr; }
	xmlFreeParserCtxt(ctxt);
	return DocPtr(doc);
}

// "xmlns:a='uri' xmlns:b="uri2"" -> registered XPath namespaces
void registerNamespaces(xmlXPathContextPtr ctx, const std::string& ns)
{
	size_t i = 0;
	while ((i = ns.find("xmlns:", i)) != std::string::npos) {
		i += 6;
		size_t eq = ns.find('=', i);
		if (eq == std::string::npos) break;
		std::string prefix = Report::trim(ns.substr(i, eq - i));
		size_t q = ns.find_first_of("'\"", eq);
		if (q == std::string::npos) break;
		size_t qe = ns.find(ns[q], q + 1);
		if (qe == std::string::npos) break;
		std::string uri = ns.substr(q + 1, qe - q - 1);
		if (!prefix.empty()) xmlXPathRegisterNs(ctx, X(prefix), X(uri));
		i = qe + 1;
	}
}

std::wstring nodeTypeString(xmlNodePtr n)
{
	switch (n->type) {
		case XML_ELEMENT_NODE: return L"element";
		case XML_ATTRIBUTE_NODE: return L"attribute";
		case XML_TEXT_NODE: return L"text";
		case XML_CDATA_SECTION_NODE: return L"cdatasection";
		case XML_ENTITY_REF_NODE: return L"entityreference";
		case XML_PI_NODE: return L"processinginstruction";
		case XML_COMMENT_NODE: return L"comment";
		case XML_DOCUMENT_NODE: case XML_HTML_DOCUMENT_NODE: return L"document";
		case XML_DOCUMENT_FRAG_NODE: return L"documentfragment";
		case XML_NAMESPACE_DECL: return L"namespace";
		default: return L"node";
	}
}

std::wstring nodeName(xmlNodePtr n)
{
	switch (n->type) {
		case XML_TEXT_NODE: return L"#text";
		case XML_CDATA_SECTION_NODE: return L"#cdata-section";
		case XML_COMMENT_NODE: return L"#comment";
		case XML_DOCUMENT_NODE: case XML_HTML_DOCUMENT_NODE: return L"#document";
		case XML_NAMESPACE_DECL: {
			auto* ns = reinterpret_cast<xmlNsPtr>(n);
			return ns->prefix ? L"xmlns:" + W(ns->prefix) : L"xmlns";
		}
		default: break;
	}
	std::wstring name = W(n->name);
	if (n->ns && n->ns->prefix && (n->type == XML_ELEMENT_NODE || n->type == XML_ATTRIBUTE_NODE))
		name = W(n->ns->prefix) + L":" + name;
	return name;
}

std::wstring nodeValue(xmlNodePtr n)
{
	if (n->type == XML_NAMESPACE_DECL) return W(reinterpret_cast<xmlNsPtr>(n)->href);
	if (n->type == XML_ELEMENT_NODE) {
		// only the direct text children, like upstream
		std::wstring v;
		for (xmlNodePtr c = n->children; c; c = c->next)
			if (c->type == XML_TEXT_NODE && c->content) v += W(c->content);
		return v;
	}
	if (n->type == XML_DOCUMENT_NODE || n->type == XML_HTML_DOCUMENT_NODE) return L"";
	xmlChar* c = xmlNodeGetContent(n);
	std::wstring v = W(c);
	xmlFree(c);
	return v;
}

// upstream's getNextParam: next key=value pair (value optionally in apostrophes) from startpos
std::wstring::size_type getNextParam(std::wstring& str, std::wstring::size_type startpos, std::wstring* key, std::wstring* val)
{
	std::wstring::size_type len = str.length();
	if (startpos == std::wstring::npos || startpos >= len || !key || !val) return std::wstring::npos;
	std::wstring::size_type keypos = str.find_first_not_of(L" \t\r\n", startpos);
	if (keypos == std::wstring::npos || keypos >= len) return std::wstring::npos;
	if (str.at(keypos) == '=') return std::wstring::npos;
	std::wstring::size_type valpos = str.find_first_of(L"=", keypos + 1);
	if (valpos == std::wstring::npos) return std::wstring::npos;
	valpos = str.find_last_not_of(L" =", valpos);
	*key = str.substr(keypos, valpos - keypos + 1);
	valpos = str.find_first_of(L"=", valpos + 1);
	if (valpos == std::wstring::npos || valpos + 1 >= len) return std::wstring::npos;
	++valpos;
	if (str.at(valpos) == ' ') valpos = str.find_first_not_of(L" ", valpos);
	if (valpos == std::wstring::npos || valpos >= len) return std::wstring::npos;
	std::wstring::size_type valendpos = valpos;
	if (str.at(valendpos) == '\'') {
		valendpos = str.find_first_of(L"'", valendpos + 1);
		if (valendpos == std::wstring::npos) valendpos = len;
		*val = str.substr(valpos + 1, valendpos - valpos - 1);
	}
	else {
		valendpos = str.find_first_of(L" \t\r\n", valendpos);
		if (valendpos == std::wstring::npos) valendpos = len;
		*val = str.substr(valpos, valendpos - valpos);
	}
	return valendpos;
}

bool isStylesheet(xmlDocPtr doc)
{
	xmlNodePtr root = doc ? xmlDocGetRootElement(doc) : nullptr;
	return root && root->ns && xmlStrEqual(root->ns->href, BAD_CAST XSL_NS) &&
		(xmlStrEqual(root->name, BAD_CAST "stylesheet") || xmlStrEqual(root->name, BAD_CAST "transform"));
}

std::string resolveAgainst(const std::string& ref, const std::string& base)
{
	if (base.empty()) return ref;
	xmlChar* r = xmlBuildURI(X(ref), X(base));
	std::string s = r ? reinterpret_cast<const char*>(r) : ref;
	xmlFree(r);
	return s;
}

}  // namespace

LibXml2Wrapper::LibXml2Wrapper(const char* xml, size_t size) : m_xml(xml ? std::string(xml, size) : std::string())
{
	wchar_t path[MAX_PATH] = { 0 };
	if (nppData._nppHandle && ::SendMessage(nppData._nppHandle, NPPM_GETFULLCURRENTPATH, MAX_PATH, (LPARAM)path) && path[0] == L'/')
		m_url = U(path);
}

LibXml2Wrapper::~LibXml2Wrapper()
{
	this->resetErrors();
}

int LibXml2Wrapper::getCapabilities()
{
	return XmlCapabilityType::ALL_OPTIONS;
}

size_t LibXml2Wrapper::fileposOf(int line, int column) const
{
	size_t pos = 0;
	for (int l = 1; l < line; ++l) {
		size_t nl = m_xml.find('\n', pos);
		if (nl == std::string::npos) return m_xml.size();
		pos = nl + 1;
	}
	if (column > 1) pos += static_cast<size_t>(column - 1);
	return std::min(pos, m_xml.size());
}

void LibXml2Wrapper::addError(int line, int column, const std::string& message)
{
	ErrorEntryType e;
	if (line > 0) {
		e.positioned = true;
		e.line = static_cast<size_t>(line);
		e.linepos = static_cast<size_t>(column > 0 ? column : 1);
		e.filepos = fileposOf(line, column) + 1;   // 1-based, like the MSXML wrapper
	}
	else {
		e.positioned = false;
		e.line = e.linepos = e.filepos = 0;
	}
	e.reason = W(message.c_str());
	this->errors.push_back(e);
}

void LibXml2Wrapper::addError(const std::wstring& message)
{
	this->errors.push_back({ false, 0, 0, 0, message });
}

bool LibXml2Wrapper::checkSyntax()
{
	this->resetErrors();
	DocPtr doc = parseText(this, m_xml, m_url, parseOptions(false));
	if (!doc && this->errors.empty()) addError(L"The document could not be parsed.");
	return doc != nullptr;
}

bool LibXml2Wrapper::checkValidity(std::wstring schemaFilename, std::wstring validationNamespace)
{
	this->resetErrors();

	// DTD validation happens while parsing when the document has a DOCTYPE
	bool dtdValid = true;
	DocPtr doc = parseText(this, m_xml, m_url, parseOptions(true) | XML_PARSE_DTDVALID, &dtdValid);
	if (!doc) {
		if (this->errors.empty()) addError(L"The document could not be parsed.");
		return false;
	}
	bool hasDtd = xmlGetIntSubset(doc.get()) != nullptr;
	if (hasDtd && !dtdValid) return false;
	this->resetErrors();   // DTD-less documents report "no DTD found" while parsing; not an error here

	// Schema: the given file, or the root element's xsi:schemaLocation / xsi:noNamespaceSchemaLocation
	std::string schemaDoc;   // an XSD importing every referenced schema
	std::string singleSchema;
	if (!schemaFilename.empty()) {
		singleSchema = U(schemaFilename);
	}
	else {
		xmlNodePtr root = xmlDocGetRootElement(doc.get());
		std::string imports;
		if (root) {
			xmlChar* nnsl = xmlGetNsProp(root, BAD_CAST "noNamespaceSchemaLocation", BAD_CAST XSI_NS);
			if (nnsl) {
				singleSchema = resolveAgainst(reinterpret_cast<const char*>(nnsl), m_url);
				xmlFree(nnsl);
			}
			xmlChar* sl = xmlGetNsProp(root, BAD_CAST "schemaLocation", BAD_CAST XSI_NS);
			if (sl) {
				gchar** parts = g_strsplit_set(reinterpret_cast<const char*>(sl), " \t\r\n", -1);
				std::vector<std::string> tokens;
				for (gchar** p = parts; *p; ++p) if (**p) tokens.push_back(*p);
				g_strfreev(parts);
				xmlFree(sl);
				for (size_t i = 0; i + 1 < tokens.size(); i += 2) {
					std::string loc = resolveAgainst(tokens[i + 1], m_url);
					gchar* nsAttr = g_markup_escape_text(tokens[i].c_str(), -1);
					gchar* locAttr = g_markup_escape_text(loc.c_str(), -1);
					imports += std::string("<xs:import namespace=\"") + nsAttr + "\" schemaLocation=\"" + locAttr + "\"/>";
					g_free(nsAttr);
					g_free(locAttr);
				}
			}
		}
		if (!imports.empty()) {
			if (!singleSchema.empty()) {
				gchar* locAttr = g_markup_escape_text(singleSchema.c_str(), -1);
				imports += std::string("<xs:import schemaLocation=\"") + locAttr + "\"/>";
				g_free(locAttr);
				singleSchema.clear();
			}
			schemaDoc = "<xs:schema xmlns:xs=\"http://www.w3.org/2001/XMLSchema\">" + imports + "</xs:schema>";
		}
	}

	if (singleSchema.empty() && schemaDoc.empty()) {
		if (!hasDtd) {
			addError(L"No DTD or XML schema is declared in the document, and no schema was given.");
			return false;
		}
		return true;   // DTD validation passed
	}

	// Validation namespace given in the dialog: the schema's targetNamespace has to match it
	(void)validationNamespace;

	xmlSchemaParserCtxtPtr pctxt = nullptr;
	DocPtr importDoc;
	if (!schemaDoc.empty()) {
		importDoc = parseText(this, schemaDoc, m_url.empty() ? std::string() : m_url, XML_PARSE_NONET);
		if (importDoc) pctxt = xmlSchemaNewDocParserCtxt(importDoc.get());
	}
	else {
		pctxt = xmlSchemaNewParserCtxt(singleSchema.c_str());
	}
	if (!pctxt) {
		addError(L"Invalid schema or missing namespace.");
		return false;
	}
	xmlSchemaSetParserStructuredErrors(pctxt, onError, this);
	xmlSchemaPtr schema = xmlSchemaParse(pctxt);
	xmlSchemaFreeParserCtxt(pctxt);
	if (!schema) {
		// errors from the schema file are about that file, not this document: unpositioned
		for (auto& e : this->errors) { e.positioned = false; e.line = e.linepos = e.filepos = 0; }
		this->errors.insert(this->errors.begin(), { false, 0, 0, 0,
			L"The referenced schema is detected as being invalid. Please fix it before using it as validation schema." });
		return false;
	}

	xmlSchemaValidCtxtPtr vctxt = xmlSchemaNewValidCtxt(schema);
	xmlSchemaSetValidStructuredErrors(vctxt, onError, this);
	int r = xmlSchemaValidateDoc(vctxt, doc.get());
	xmlSchemaFreeValidCtxt(vctxt);
	xmlSchemaFree(schema);
	if (r != 0 && this->errors.empty()) addError(L"The document is not valid.");
	return r == 0;
}

std::vector<XPathResultEntryType> LibXml2Wrapper::xpathEvaluate(std::wstring xpath, std::wstring ns)
{
	std::vector<XPathResultEntryType> res;
	this->resetErrors();

	DocPtr doc = parseText(this, m_xml, m_url, parseOptions(false));
	if (!doc) return res;

	xmlXPathContextPtr ctx = xmlXPathNewContext(doc.get());
	if (!ctx) return res;
	xmlXPathSetErrorHandler(ctx, onError, this);
	registerNamespaces(ctx, U(ns));

	std::string expr = U(xpath);
	xmlXPathObjectPtr obj = xmlXPathEvalExpression(X(expr), ctx);
	if (!obj) {
		this->errors.push_back({ false, 0, 0, 0, L"Error: error on XPath expression, or missing namespace definition." });
		for (auto& e : this->errors) { e.positioned = false; e.line = e.linepos = e.filepos = 0; }
	}
	else {
		switch (obj->type) {
			case XPATH_NODESET:
				if (obj->nodesetval)
					for (int i = 0; i < obj->nodesetval->nodeNr; ++i) {
						xmlNodePtr n = obj->nodesetval->nodeTab[i];
						res.push_back({ nodeTypeString(n), nodeName(n), nodeValue(n) });
					}
				break;
			case XPATH_BOOLEAN:
				res.push_back({ L"boolean", L"", obj->boolval ? L"true" : L"false" });
				break;
			case XPATH_NUMBER: {
				xmlChar* s = xmlXPathCastNumberToString(obj->floatval);
				res.push_back({ L"number", L"", W(s) });
				xmlFree(s);
				break;
			}
			case XPATH_STRING:
				res.push_back({ L"string", L"", W(obj->stringval) });
				break;
			default:
				break;
		}
		xmlXPathFreeObject(obj);
	}
	xmlXPathFreeContext(ctx);
	return res;
}

bool LibXml2Wrapper::xslTransform(std::wstring xslfile, XSLTransformResultType* out, std::wstring options, UniMode srcEncoding)
{
	this->resetErrors();

	// the active document may be the XML or the XSL; with an XSL, the selected file is the XML
	DocPtr current = parseText(this, m_xml, m_url, parseOptions(false));
	if (!current) {
		if (this->errors.empty())
			addError(L"An error occurred during current source loading. Please check source validity. Transformation aborted.");
		return false;
	}
	const bool currentIsXsl = isStylesheet(current.get());
	const std::string file = U(xslfile);

	DocPtr xml, xsl;
	if (currentIsXsl) {
		xsl = std::move(current);
		xml = parseFile(this, file, parseOptions(false));
		if (!xml) {
			if (this->errors.empty()) addError(L"An error occurred during XML loading. Please check XML validity. Transformation aborted.");
			for (auto& e : this->errors) e.positioned = false;
			return false;
		}
	}
	else {
		xml = std::move(current);
		xsl = parseFile(this, file, XML_PARSE_NONET);
		if (!xsl) {
			if (this->errors.empty()) addError(L"An error occurred during XSL loading. Please check XSL validity. Transformation aborted.");
			for (auto& e : this->errors) e.positioned = false;
			return false;
		}
	}

	TextErrors texts;
	xsltSetGenericErrorFunc(&texts, TextErrors::cb);
	xsltStylesheetPtr style = xsltParseStylesheetDoc(xsl.get());
	if (!style) {
		texts.flushTo(this);
		xsltSetGenericErrorFunc(nullptr, nullptr);
		this->errors.insert(this->errors.begin(), { false, 0, 0, 0, L"The XSL stylesheet is not valid. Transformation aborted." });
		return false;
	}
	xsl.release();   // owned by the stylesheet now

	// parameters: name=value name2='value 2' (string values, quoted for XPath by libxslt)
	std::vector<std::string> kv;
	std::wstring::size_type i = std::wstring::npos;
	std::wstring key, val;
	while ((i = getNextParam(options, i == std::wstring::npos ? 0 : i + 1, &key, &val)) != std::wstring::npos) {
		kv.push_back(U(key));
		kv.push_back(U(val));
		if (i >= options.length()) break;
	}
	std::vector<const char*> params;
	for (auto& s : kv) params.push_back(s.c_str());
	params.push_back(nullptr);

	xsltTransformContextPtr tctxt = xsltNewTransformContext(style, xml.get());
	xsltSetTransformErrorFunc(tctxt, &texts, TextErrors::cb);
	xsltQuoteUserParams(tctxt, params.data());
	xmlDocPtr result = xsltApplyStylesheetUser(style, xml.get(), nullptr, nullptr, nullptr, tctxt);
	const bool failed = !result || tctxt->state == XSLT_STATE_ERROR || tctxt->state == XSLT_STATE_STOPPED;
	xsltFreeTransformContext(tctxt);

	bool ok = false;
	if (failed) {
		texts.flushTo(this);
		this->errors.insert(this->errors.begin(), { false, 0, 0, 0, L"An error occurred during XSL transformation" });
	}
	else {
		xmlChar* buf = nullptr;
		int len = 0;
		if (xsltSaveResultToString(&buf, &len, result, style) == 0) {
			std::string data = buf ? std::string(reinterpret_cast<const char*>(buf), static_cast<size_t>(len)) : std::string();
			xmlFree(buf);
			// The editor holds UTF-8 text: output in another encoding is converted back to UTF-8 and the
			// document's encoding is set to match the xsl:output declaration (saved in that encoding)
			const char* enc = style->encoding ? reinterpret_cast<const char*>(style->encoding) : nullptr;
			if (enc && g_ascii_strcasecmp(enc, "UTF-8") != 0 && g_ascii_strcasecmp(enc, "UTF8") != 0) {
				gchar* conv = g_convert(data.data(), static_cast<gssize>(data.size()), "UTF-8", enc, nullptr, nullptr, nullptr);
				if (conv) { data = conv; g_free(conv); }
				out->encoding = Report::getEncoding(W(enc).c_str());
			}
			else {
				out->encoding = enc ? UniMode::uniCookie : srcEncoding;
			}
			out->data = data;
			ok = true;
		}
		else {
			addError(L"An unexpected error occurred during XSL transformation");
		}
	}
	xsltSetGenericErrorFunc(nullptr, nullptr);
	if (result) xmlFreeDoc(result);
	xsltFreeStylesheet(style);
	return ok;
}
