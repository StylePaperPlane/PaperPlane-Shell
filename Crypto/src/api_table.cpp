#include "api_table.h"

#include <winternl.h>

namespace {

enum RbColor : unsigned char { kRed, kBlack };

struct RbNode {
    DWORD key;
    FARPROC value;
    RbNode* left;
    RbNode* right;
    RbNode* parent;
    RbColor color;
};

struct LdrDataTableEntry {
    LIST_ENTRY inLoadOrderLinks;
    LIST_ENTRY inMemoryOrderLinks;
    LIST_ENTRY inInitializationOrderLinks;
    PVOID dllBase;
    PVOID entryPoint;
    ULONG sizeOfImage;
    UNICODE_STRING fullDllName;
    UNICODE_STRING baseDllName;
};

RbNode g_nodePool[32];
int g_poolIndex = 0;
RbNode g_sentinel = {0, nullptr, nullptr, nullptr, nullptr, kBlack};
RbNode* g_root = &g_sentinel;

RbNode* Nil() {
    return &g_sentinel;
}

RbNode* AllocateNode(DWORD key, FARPROC value) {
    RbNode* node = &g_nodePool[g_poolIndex++];
    node->key = key;
    node->value = value;
    node->left = Nil();
    node->right = Nil();
    node->parent = Nil();
    node->color = kRed;
    return node;
}

void RotateLeft(RbNode*& root, RbNode* node) {
    RbNode* child = node->right;
    node->right = child->left;
    if (child->left != Nil()) {
        child->left->parent = node;
    }

    child->parent = node->parent;
    if (node->parent == Nil()) {
        root = child;
    } else if (node == node->parent->left) {
        node->parent->left = child;
    } else {
        node->parent->right = child;
    }

    child->left = node;
    node->parent = child;
}

void RotateRight(RbNode*& root, RbNode* node) {
    RbNode* child = node->left;
    node->left = child->right;
    if (child->right != Nil()) {
        child->right->parent = node;
    }

    child->parent = node->parent;
    if (node->parent == Nil()) {
        root = child;
    } else if (node == node->parent->right) {
        node->parent->right = child;
    } else {
        node->parent->left = child;
    }

    child->right = node;
    node->parent = child;
}

void InsertFixup(RbNode*& root, RbNode* node) {
    while (node->parent->color == kRed) {
        if (node->parent == node->parent->parent->left) {
            RbNode* uncle = node->parent->parent->right;
            if (uncle->color == kRed) {
                node->parent->color = kBlack;
                uncle->color = kBlack;
                node->parent->parent->color = kRed;
                node = node->parent->parent;
            } else {
                if (node == node->parent->right) {
                    node = node->parent;
                    RotateLeft(root, node);
                }

                node->parent->color = kBlack;
                node->parent->parent->color = kRed;
                RotateRight(root, node->parent->parent);
            }
        } else {
            RbNode* uncle = node->parent->parent->left;
            if (uncle->color == kRed) {
                node->parent->color = kBlack;
                uncle->color = kBlack;
                node->parent->parent->color = kRed;
                node = node->parent->parent;
            } else {
                if (node == node->parent->left) {
                    node = node->parent;
                    RotateRight(root, node);
                }

                node->parent->color = kBlack;
                node->parent->parent->color = kRed;
                RotateLeft(root, node->parent->parent);
            }
        }
    }

    root->color = kBlack;
}

void Insert(DWORD key, FARPROC value) {
    RbNode* node = AllocateNode(key, value);
    RbNode* parent = Nil();
    RbNode* current = g_root;

    while (current != Nil()) {
        parent = current;
        if (key < current->key) {
            current = current->left;
        } else if (key > current->key) {
            current = current->right;
        } else {
            current->value = value;
            return;
        }
    }

    node->parent = parent;
    if (parent == Nil()) {
        g_root = node;
    } else if (key < parent->key) {
        parent->left = node;
    } else {
        parent->right = node;
    }

    InsertFixup(g_root, node);
}

FARPROC Search(DWORD key) {
    RbNode* current = g_root;
    while (current != Nil()) {
        if (key == current->key) {
            return current->value;
        }

        current = (key < current->key) ? current->left : current->right;
    }

    return nullptr;
}

FARPROC ResolveByHash(HMODULE module, DWORD targetHash) {
    if (module == nullptr) {
        return nullptr;
    }

    BYTE* base = reinterpret_cast<BYTE*>(module);
    IMAGE_DOS_HEADER* dosHeader = reinterpret_cast<IMAGE_DOS_HEADER*>(base);
    if (dosHeader->e_magic != IMAGE_DOS_SIGNATURE) {
        return nullptr;
    }

    IMAGE_NT_HEADERS* ntHeaders = reinterpret_cast<IMAGE_NT_HEADERS*>(base + dosHeader->e_lfanew);
    if (ntHeaders->Signature != IMAGE_NT_SIGNATURE) {
        return nullptr;
    }

    const DWORD exportRva = ntHeaders->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_EXPORT].VirtualAddress;
    if (exportRva == 0) {
        return nullptr;
    }

    IMAGE_EXPORT_DIRECTORY* exportDirectory = reinterpret_cast<IMAGE_EXPORT_DIRECTORY*>(base + exportRva);
    DWORD* names = reinterpret_cast<DWORD*>(base + exportDirectory->AddressOfNames);
    WORD* ordinals = reinterpret_cast<WORD*>(base + exportDirectory->AddressOfNameOrdinals);
    DWORD* functions = reinterpret_cast<DWORD*>(base + exportDirectory->AddressOfFunctions);

    for (DWORD index = 0; index < exportDirectory->NumberOfNames; ++index) {
        const char* functionName = reinterpret_cast<const char*>(base + names[index]);
        if (HashDjb2(functionName) == targetHash) {
            return reinterpret_cast<FARPROC>(base + functions[ordinals[index]]);
        }
    }

    return nullptr;
}

HMODULE GetKernel32FromPeb() {
#ifdef _M_X64
    PEB* peb = reinterpret_cast<PEB*>(__readgsqword(0x60));
#else
    PEB* peb = reinterpret_cast<PEB*>(__readfsdword(0x30));
#endif

    PEB_LDR_DATA* ldr = peb->Ldr;
    LIST_ENTRY* head = &ldr->InMemoryOrderModuleList;
    LIST_ENTRY* current = head->Flink;

    while (current != head) {
        LdrDataTableEntry* entry = CONTAINING_RECORD(current, LdrDataTableEntry, inMemoryOrderLinks);
        if (entry->baseDllName.Buffer != nullptr) {
            const wchar_t* name = entry->baseDllName.Buffer;
            if ((name[0] == L'K' || name[0] == L'k') &&
                (name[1] == L'E' || name[1] == L'e') &&
                name[6] == L'3' &&
                name[7] == L'2') {
                return reinterpret_cast<HMODULE>(entry->dllBase);
            }
        }

        current = current->Flink;
    }

    return nullptr;
}

}  // namespace

bool InitializeApiTable() {
    HMODULE kernel32 = GetKernel32FromPeb();
    if (kernel32 == nullptr) {
        return false;
    }

    constexpr DWORD hashes[] = {
        H_CreateToolhelp32Snapshot,
        H_Process32FirstW,
        H_Process32NextW,
        H_CloseHandle,
        H_OpenProcess,
        H_VirtualAllocEx,
        H_WriteProcessMemory,
        H_CreateRemoteThread,
        H_WaitForSingleObject,
        H_LoadLibraryA,
    };

    g_root = Nil();
    g_poolIndex = 0;

    for (DWORD hash : hashes) {
        FARPROC address = ResolveByHash(kernel32, hash);
        if (address == nullptr) {
            return false;
        }
        Insert(hash, address);
    }

    return true;
}

FARPROC LookupApi(ApiHash hash) {
    return Search(hash);
}
