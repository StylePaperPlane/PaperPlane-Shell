#include "pch.h"
#include "Views/TerminalLexer.h"

#include "ThirdParty/Scintilla/ILexer.h"

namespace rpc::ui::views {
namespace {

class TerminalLexer final : public Scintilla::ILexer5 {
public:
    explicit TerminalLexer(Scintilla::ILexer5* lexer) : lexer_(lexer) {}

    int SCI_METHOD Version() const override { return lexer_->Version(); }
    void SCI_METHOD Release() override { lexer_->Release(); delete this; }
    const char* SCI_METHOD PropertyNames() override { return lexer_->PropertyNames(); }
    int SCI_METHOD PropertyType(const char* name) override { return lexer_->PropertyType(name); }
    const char* SCI_METHOD DescribeProperty(const char* name) override { return lexer_->DescribeProperty(name); }
    Sci_Position SCI_METHOD PropertySet(const char* key, const char* value) override { return lexer_->PropertySet(key, value); }
    const char* SCI_METHOD DescribeWordListSets() override { return lexer_->DescribeWordListSets(); }
    Sci_Position SCI_METHOD WordListSet(int index, const char* words) override { return lexer_->WordListSet(index, words); }
    void SCI_METHOD Lex(Sci_PositionU first, Sci_Position length, int style, Scintilla::IDocument* document) override {
        lexer_->Lex(first, length, style, document);
        // The draft is one document line. Keep its leading layout tab protected after shell lexing.
        if (first == 0 && length >= kDraftStart) {
            document->StartStyling(0);
            document->SetStyleFor(kDraftStart, static_cast<char>(kPromptSpacerStyle));
            document->StartStyling(length);
        }
    }
    void SCI_METHOD Fold(Sci_PositionU first, Sci_Position length, int style, Scintilla::IDocument* document) override {
        lexer_->Fold(first, length, style, document);
    }
    void* SCI_METHOD PrivateCall(int operation, void* pointer) override { return lexer_->PrivateCall(operation, pointer); }
    int SCI_METHOD LineEndTypesSupported() override { return lexer_->LineEndTypesSupported(); }
    int SCI_METHOD AllocateSubStyles(int base, int count) override { return lexer_->AllocateSubStyles(base, count); }
    int SCI_METHOD SubStylesStart(int base) override { return lexer_->SubStylesStart(base); }
    int SCI_METHOD SubStylesLength(int base) override { return lexer_->SubStylesLength(base); }
    int SCI_METHOD StyleFromSubStyle(int style) override { return lexer_->StyleFromSubStyle(style); }
    int SCI_METHOD PrimaryStyleFromStyle(int style) override { return lexer_->PrimaryStyleFromStyle(style); }
    void SCI_METHOD FreeSubStyles() override { lexer_->FreeSubStyles(); }
    void SCI_METHOD SetIdentifiers(int style, const char* identifiers) override { lexer_->SetIdentifiers(style, identifiers); }
    int SCI_METHOD DistanceToSecondaryStyles() override { return lexer_->DistanceToSecondaryStyles(); }
    const char* SCI_METHOD GetSubStyleBases() override { return lexer_->GetSubStyleBases(); }
    int SCI_METHOD NamedStyles() override { return lexer_->NamedStyles(); }
    const char* SCI_METHOD NameOfStyle(int style) override { return lexer_->NameOfStyle(style); }
    const char* SCI_METHOD TagsOfStyle(int style) override { return lexer_->TagsOfStyle(style); }
    const char* SCI_METHOD DescriptionOfStyle(int style) override { return lexer_->DescriptionOfStyle(style); }
    const char* SCI_METHOD GetName() override { return lexer_->GetName(); }
    int SCI_METHOD GetIdentifier() override { return lexer_->GetIdentifier(); }
    const char* SCI_METHOD PropertyGet(const char* key) override { return lexer_->PropertyGet(key); }

private:
    Scintilla::ILexer5* lexer_;
};

}

void InstallTerminalLexer(const winrt::WinUIEditor::Editor& editor, ShellDialect dialect) {
    using LexerFactory = Scintilla::ILexer5* (WINAPI*)(const char*);
    const auto library = GetModuleHandleW(L"WinUIEditor.dll");
    winrt::check_bool(library != nullptr);
    const auto create = reinterpret_cast<LexerFactory>(GetProcAddress(library, "CreateLexer"));
    winrt::check_bool(create != nullptr);
    const auto lexer = create(dialect == ShellDialect::PowerShell ? "powershell" : "batch");
    winrt::check_bool(lexer != nullptr);
    editor.SetILexer(reinterpret_cast<std::uintptr_t>(new TerminalLexer(lexer)));
    if (dialect == ShellDialect::PowerShell) {
        editor.SetKeyWords(0, L"begin break catch class continue data define do dynamicparam else elseif end enum exit "
            L"filter finally for foreach from function if in param process return switch throw trap try until using var while workflow");
        editor.SetKeyWords(1, L"add-content clear-host compare-object copy-item export-csv foreach-object get-childitem "
            L"get-command get-content get-date get-help get-item get-location get-member get-process get-service get-variable "
            L"import-csv invoke-command move-item new-item out-file read-host remove-item rename-item select-object "
            L"set-content set-location set-variable sort-object start-process stop-process where-object write-error write-host write-output");
        editor.SetKeyWords(2, L"cat cd clear cls cp diff dir echo gci gc gi gl gps ls man md mv pwd rm select sleep sort type where");
    } else {
        editor.SetKeyWords(0, L"assoc break call cd chcp chdir cls color copy date del dir echo endlocal erase exit for ftype "
            L"goto if md mkdir mklink move path pause popd prompt pushd rd rem ren rename rmdir set setlocal shift start "
            L"time title type ver verify vol");
    }
}

}
