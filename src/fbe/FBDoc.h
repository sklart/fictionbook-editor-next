// FBDoc.h: interface for the FBDoc class.
//
//////////////////////////////////////////////////////////////////////

#if !defined(AFX_FBDOC_H__205AB072_350A_4D2F_B58B_61BBC255FFE5__INCLUDED_)
#define AFX_FBDOC_H__205AB072_350A_4D2F_B58B_61BBC255FFE5__INCLUDED_

#if _MSC_VER > 1000
#pragma once
#endif // _MSC_VER > 1000

#include "FBEView.h"
#include "document\\DocumentEditorHost.h"
#include "FictionBookFileType.h"
#include <vector>
#include <functional>
#include <memory>
#include "binary/BinaryStore.h"

namespace FbeScripts { struct BatchScriptInvocation; }

namespace FB // put all FB2 related stuff into its own namespace
{
// Single-transition proof. Holding the root also prevents identity reuse while
// validating that its markup revision has not changed.
struct SourceCanonicalProof {
  MSHTML::IHTMLElementPtr root;
  long version = -1;
  bool canonical = false;
};
// an fb2 document in-memory representation
class Doc
{
public:
  struct RecoveryBinaryEntry {
    CString id, mime;
    std::shared_ptr<const CComVariant> payload;
  };
  using RecoveryBinarySnapshot = std::vector<RecoveryBinaryEntry>;
  bool CaptureRecoveryBinaries(RecoveryBinarySnapshot& snapshot);
  static bool SameRecoveryBinaries(const RecoveryBinarySnapshot& left, const RecoveryBinarySnapshot& right);
  FbeBinary::BinaryStore m_binaryStore;
  void ReconcileBinaryStore();
  CString BinaryInfo(const CString& id, bool countReferences = false);
  CString UniqueBinaryId(const CString& preferred);
  void BinaryStoreNotification(const CString& action, IDispatch* element);
  void TraceBinaryStore() const;
  static Doc* BinaryOwner(const GUID& identity);
  unsigned m_binaryLegacyDepth = 0;
  bool m_binaryDuplicateIds = false;
  // document encoding
  CString		m_encoding;

  // owner frame
  HWND			m_frame;

  // document text is stored here
  //CFBEView		m_desc;
  CFBEView		m_body;
	DocumentEditorHost m_editor;
	const GUID& ClipboardIdentity() const { return m_clipboard_identity; }

  // filename
  CString		m_filename;
  bool			m_namevalid;
  FictionBookFileType m_file_type;
  bstr_t		m_save_marker;

  static bool			  m_fast_mode;

  MSHTML::IHTMLElementPtr m_saved_element;

  // construction and destruction
  Doc(HWND hWndFrame);
  ~Doc();

  void		SaveSelectedPos();
  void		DeleteSaveMarker();
  long		GetSavedPos(bstr_t& dom, bool deleteMarker = true);

  // loading and savingaa
  bool	  CreateBlank(HWND hWndParent);
  void    PositionNewCaret();
  bool    LoadImported(HWND hWndParent, const MSXML2::IXMLDOMDocument2Ptr& document);
  bool	  Load(HWND hWndParent,const CString& filename);
  bool    Load(HWND hWndParent, const CString& storagePath, const CString& logicalName,
               const std::vector<unsigned char>& rawBytes);
  //bool	  LoadFromDOM(HWND hWndParent,MSXML2::IXMLDOMDocument2 *dom);
  bool	  LoadFromHTML(HWND hWndParent,const CString& filename, IStream* rawSource = NULL, bool newDocument = false,
          MSXML2::IXMLDOMDocument2* importedDocument = nullptr);
  MSXML2::IXMLDOMDocument2Ptr CreateDOM(const CString& encoding, bool compactBinaries = true, bool normalizeLiveLinks = true, const SourceCanonicalProof* sourceProof = nullptr);
  MSXML2::IXMLDOMDocument2Ptr CreateDOMForAnalysis(CString* errorMessage = NULL);
  MSXML2::IXMLDOMDocument2Ptr CreateScriptingSnapshot(const CString& encoding, CString& errorMessage);
  bool CheckVisualNestingForConversion(bool nativeNestingProved = false, SourceCanonicalProof* sourceProof = nullptr);
  static bool HasCanonicalNormalizationTree(MSHTML::IHTMLElementPtr root, bool traceFailure = false, bool* needsLinkFixup = nullptr);
  static bool SourceNormalizationProofEnabled(bool linkImport = false);
  bool IsSerializationUnsafe() const { return m_serialization_unsafe; }
  bool IsSaveTransactionActive() const { return m_save_transaction_active; }
  CString EffectiveSaveEncoding() const;
  void SetScriptSaveEncoding(const CString& encoding);
  const CString& SaveEncodingCheckpoint() const { return m_saved_script_encoding; }
  void RestoreSaveEncodingCheckpoint(const CString& encoding) { m_saved_script_encoding = encoding; }
  static MSXML2::IXMLDOMDocument2Ptr CreateDetachedScriptingXml(bool freeThreaded = false);
  static HRESULT ValidateScriptingXml(BSTR source, bool& valid, int& line, int& column, CString& message,
      FictionBookFileType type = FictionBookFileType::Fb2);
  HRESULT InvokeFunc(LPCOLESTR FuncName, CComVariant *params, int count, CComVariant &vtResult, bool quiet = false);
  void	  ShowDescription(bool Show);
  HRESULT RunScript(LPCOLESTR filePath, bool reportFailure = false, FbeScripts::BatchScriptInvocation* invocation = nullptr);
  bool HasScriptSaveEncoding() const { return m_script_encoding_override; }
  VARIANT_BOOL Doc::CheckScript(LPCOLESTR filePath);

  bool	  Save(const CString& filename);
  bool    SerializeToMemory(std::vector<unsigned char>& output, FictionBookFileType targetType);
  FictionBookFileType GetDocumentFileType() const { return m_file_type; }
	void SetDocumentFileType(FictionBookFileType type) { m_file_type = type; }

  HRESULT GetLastSaveError() const { return m_last_save_error; }
  bool    SaveRecoveryCopy(const CString& filename);
  bool    SaveRecoveryCopy(const CString& filename,
      const std::function<bool(const CString&, const CString&)>& commit);
  MSXML2::IXMLDOMDocument2Ptr PrepareBackgroundRecovery(const CString& filename, FictionBookFileType& type);
  struct BackgroundRecoveryPreparation;
  enum class RecoveryPreparationResult { Ready, Changed, Failed };
  std::shared_ptr<BackgroundRecoveryPreparation> CaptureBackgroundRecoveryPreparation(const CString& filename, FictionBookFileType& type);
  RecoveryPreparationResult BuildBackgroundRecoveryPreparation(BackgroundRecoveryPreparation& preparation);
  RecoveryPreparationResult VerifyBackgroundRecoveryPreparation(BackgroundRecoveryPreparation& preparation, MSXML2::IXMLDOMDocument2Ptr& document);
  static bool WriteBackgroundRecovery(MSXML2::IXMLDOMDocument2Ptr& document, FictionBookFileType type,
                                     const CString& schemaPath, const CString& destination, CString& temporaryFile);
  bool    RecoverySnapshotInProgress() const { return m_recoverySnapshotInProgress || m_userSaveInProgress; }
  bool    BeginUserSave() { if (RecoverySnapshotInProgress()) return false; m_userSaveInProgress = true; return true; }
  void    EndUserSave() { m_userSaveInProgress = false; }
  void    ProtectSavedBinaries(RecoveryBinarySnapshot& snapshot);
  void    ArmScriptDescriptionCheck();
  bool	  Validate(int &errline,int &errcol) {
    AU::CPersistentWaitCursor wc;
    return SaveToFile(CString(),true,&errline,&errcol);
  }
  // sourceOverride is used by the internal XML-scripting backend.  It takes
  // the exact same production SAX/schema/FBD path as Source validation.
  bool	  SetXMLAndValidate(HWND sci,bool fValidateOnly,int& errline,int& errcol,CString* errorMessage=NULL, BSTR sourceOverride=NULL);
  HRESULT ValidateForScripting(BSTR sourceOverride, bool& valid, int& line, int& column, CString& message,
      FictionBookFileType targetType = FictionBookFileType::Unknown);
  HRESULT TextToXML(BSTR text, MSXML2::IXMLDOMDocument2Ptr *xml);

  //bool	  SetXML(MSXML2::IXMLDOMDocument2 *dom);
  bool	  Save();

  // changes
  bool    DocChanged(bool reconcileTemplate = true);

	void AdvanceDocVersionIfUnchanged(long before, long after) {
		if (before >= 0 && after >= before && m_body_ver == before &&
			m_editor.GetVersionNumber() == after && !m_editor.IsFormChanged()) m_body_ver = after;
	}

    bool ConsumePostSaveChanges() { const bool changed = m_postSaveChanges; m_postSaveChanges = false; return changed; }
	void MarkSavePoint();
	void CaptureNewTemplateBaseline();
	void ReconcileNewTemplateAfterUndo();
	void ReconcileDescriptionSavepoint(bool sectionStructureUndo = false);
	void ReconcileUnchangedStartupTemplate();
	struct UndoSavepoints {
		long savedVersion, recoveryVersion;
		_bstr_t savedHtml, recoveryHtml;
		bool hasSaved, hasRecovery, reconcile, clean, recoveryClean;
	};
	UndoSavepoints CaptureUndoSavepoints() {
		return {m_body_ver, m_body_cp, m_savedBodyHtml, m_recoveryBodyHtml,
			m_hasSavedBodyHtml, m_hasRecoveryBodyHtml, m_reconcilePasteHistoryClean, !DocChanged(), !DocRelChanged()};
	}
	void RestoreUndoSavepoints(const UndoSavepoints& state) {
		++m_recoveryCheckpointGeneration;
		m_body_ver = state.clean ? m_editor.GetVersionNumber() : state.savedVersion;
		m_body_cp = state.recoveryClean ? m_editor.GetVersionNumber() : state.recoveryVersion;
		m_savedBodyHtml = state.savedHtml; m_recoveryBodyHtml = state.recoveryHtml;
		m_hasDescriptionSavepoint = false;
		m_hasSavedBodyHtml = state.hasSaved; m_hasRecoveryBodyHtml = state.hasRecovery;
		m_reconcilePasteHistoryClean = state.reconcile;
	}
	void RestoreCleanAfterPasteUndo(long originalVersion, bool saveClean, bool recoveryClean) {
		if (saveClean && (m_body_ver == originalVersion || m_body_ver == -1)) MarkSavePoint();
		if (recoveryClean && (m_body_cp == originalVersion || m_body_cp == -1)) MarkDocCP();
		m_reconcilePasteHistoryClean = !saveClean || !recoveryClean;
	}
  void	  ResetSavePoint() { m_body_ver=-1; m_reconcilePasteHistoryClean = false; m_hasNewTemplateBaseline = false; m_newTemplateXml.Empty(); m_hasDescriptionSavepoint = false; }

	void MarkDocCP();
	void MarkDocCPIfChanged(bool force = false);
	void RecordSourceProjectionCheckpoint();
	bool SourceProjectionCheckpointDisplaced() const;
	bool ReconcileSourceProjectionCheckpoint();
	void RestoreCleanIfBodyMatches();
  bool	  DocRelChanged() { 
	  return m_body_cp!=m_editor.GetVersionNumber() ||
//		  m_desc_cp!=m_desc.GetVersionNumber() || 
		  m_editor.IsFormCP();
  }

  // IDs
  void	  BinIDsToComboBox(CComboBox& box);
  void	  ParaIDsToComboBox(CComboBox& box);

  // binary objects
  BSTR PrepareDefaultId(const CString& filename);
  void AddBinary(const CString& filename);
  HRESULT ImportBinary(const CString& filename, CString& errorMessage, bool* converted = NULL, bool flattenTransparentJpeg = false);
  HRESULT AddBinaryData(const BYTE* data, size_t size, const CString& logicalFileName, const CString& mimeType);

  // config
  void	  ApplyConfChanges();
  void      ApplyThemeAppearance();

  // active document table
  static Doc  *LocateDocument(const wchar_t *id);
  static Doc* m_active_doc;

  // binary objects
  bool GetBinary(const wchar_t *id,_variant_t& vt);
  
	// Word lists
	struct Word
	{
		CString word;
		CString replacement;
		int count;
		int flags;

		Word() : count(0), flags(0) { }
		Word(CString& word, int count) : word(word), count(count), flags(0) { }
	};

	enum
	{
		GW_INCLUDE_HYPHENS	= 1,
		GW_HYPHENS_ONLY		= 2,
		GW_SORT_BY_COUNT	= 4
	};

	void GetWordList(int flags, CSimpleArray<Word>& words, CString tagName);

private:
	GUID m_clipboard_identity = GUID_NULL;
  bool m_recoverySnapshotInProgress = false;
  bool m_userSaveInProgress = false;
  bool m_preserveSavedBinarySnapshot = false;
  bool m_scriptDescriptionCheckArmed = false;
  CString m_scriptSavedDescription;
  RecoveryBinarySnapshot m_savedBinarySnapshot;
  bool m_savedBinarySnapshotValid = false;
  bool SavedBinaryMatches();
  //long		    m_desc_ver;
  long		    m_body_ver;
  //long		    m_desc_cp;
  long		    m_body_cp;
	_bstr_t m_savedBodyHtml, m_recoveryBodyHtml;
	bool m_hasSavedBodyHtml = false, m_hasRecoveryBodyHtml = false;
	CString m_newTemplateXml;
	bool m_hasNewTemplateBaseline = false, m_newTemplateEdited = false;
	bool m_reconcilePasteHistoryClean = false;
	CString m_savedDescriptionState;
	long m_sourceProjectionVersion = -1;
	unsigned long long m_recoveryCheckpointGeneration = 0, m_sourceProjectionGeneration = 0;
	CString m_sourceProjectionDescription;
	unsigned long long m_sourceProjectionBinaryRevision = 0, m_sourceProjectionLegacyEpoch = 0;
	unsigned long long m_savedBinaryRevision = 0, m_savedLegacyEpoch = 0, m_binaryLegacyEpoch = 0;
	bool m_hasDescriptionSavepoint = false;
	bool CaptureBodyCheckpoint(_bstr_t& html, const _bstr_t* reusable = nullptr);
	void SetSavePoint(const _bstr_t* verifiedBody, const CString* verifiedDescription, RecoveryBinarySnapshot* persistedBinaries);
	void FinalizeNativeSave(bool changed, const _bstr_t& verifiedBody, const CString& verifiedDescription, RecoveryBinarySnapshot& persistedBinaries);
	bool CaptureBodyHtml(_bstr_t& html);
	bool CaptureDescriptionState(CString& state, bool allowLegacy = false);

  // Последняя ошибка операции сохранения. Нужна, чтобы интерфейс мог
  // предложить «Сохранить как» при отказе в доступе к исходному файлу.

  HRESULT      m_last_save_error;

  // A failed table serialization check can mean that Normalize has already
  // mutated the visual DOM. Do not allow a later Save to overwrite data.
  bool         m_serialization_unsafe;
  bool         m_save_transaction_active;
  bool m_script_encoding_override = false;
  CString m_saved_script_encoding;
  static HRESULT ValidateScriptingDocument(Doc* owner, FictionBookFileType type, BSTR source,
      bool& valid, int& line, int& column, CString& message);
  bool         m_postSaveChanges = false;

  // saving support
  struct RecoveryDocumentSnapshot {
    MSXML2::IXMLDOMDocument2Ptr document;
    _bstr_t body;
    CString description;
    unsigned long long binaryRevision = 0;
    long version = 0;
  };
  RecoveryDocumentSnapshot CaptureRecoveryDocument(FictionBookFileType targetType, bool freeThreaded);
  RecoveryDocumentSnapshot CaptureRecoveryState();
  void BuildRecoveryDocument(RecoveryDocumentSnapshot& snapshot, FictionBookFileType targetType, bool freeThreaded);
  bool RecoveryStateVersionMatches(const RecoveryDocumentSnapshot& snapshot);
  bool RecoveryDocumentMatches(const RecoveryDocumentSnapshot& snapshot);
  bool	  SaveToFile(const CString& filename,bool fValidateOnly=false,int *errline=NULL,int *errcol=NULL,
                   bool reportAccessDenied=true, bool *contentChangedAfterSerialization=NULL,
                   _bstr_t* verifiedBody = nullptr, CString* verifiedDescription = nullptr);
  MSXML2::IXMLDOMDocument2Ptr CreateDOMImp(const CString& encoding, bool compactBinaries,
                                           FictionBookFileType targetType, bool normalizeVisualDom = true,
                                           bool analysisSnapshot = false, CString* analysisError = NULL,
                                           bool normalizeLiveLinks = true, bool normalizeDetached = false,
                                           _bstr_t* serializedBody = NULL, CString* serializedDescription = NULL,
                                           bool* capturedSerializedState = NULL, bool freeThreaded = false, const SourceCanonicalProof* sourceProof = nullptr);

  // loading support
	void	  TransformXML(MSXML2::IXSLTemplatePtr tp,MSXML2::IXMLDOMDocument2Ptr doc,
		       DocumentEditorHost& dest);
  CString MyID() { CString ret; ret.Format(_T("%llu"),static_cast<unsigned long long>(reinterpret_cast<ULONG_PTR>(this))); return ret; }
  CString MyURL(const wchar_t *part) { CString ret; ret.Format(_T("fbw-internal:%s:%s"),MyID().GetString(),part); return ret; }

  static CSimpleMap<Doc*,Doc*>	m_active_docs;  

public:
	MSHTML::IHTMLDOMNodePtr MoveNode(MSHTML::IHTMLDOMNodePtr from, MSHTML::IHTMLDOMNodePtr to, MSHTML::IHTMLDOMNodePtr insertBefore);
	void SetFastMode(bool fast);
	bool GetFastMode();
	int GetSelectedPos();

	CString GetOpenFileName()const;

private:
	void FastMode();
};

} // namespace FB
#endif // !defined(AFX_FBDOC_H__205AB072_350A_4D2F_B58B_61BBC255FFE5__INCLUDED_)
