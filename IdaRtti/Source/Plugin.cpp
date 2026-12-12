#include <ida.hpp>
#include <idp.hpp>

#include <auto.hpp>
#include <kernwin.hpp>
#include <loader.hpp>

#include "Annotate.hpp"
#include "Cache.hpp"
#include "ClassList.hpp"
#include "IconData.hpp"
#include "Image.hpp"
#include "Itanium.hpp"
#include "Msvc.hpp"

namespace rtti {
namespace {

constexpr u16 kApplyTypes = 1 << 0;
constexpr u16 kApplyNames = 1 << 1;
constexpr u16 kAddComments = 1 << 2;
constexpr u16 kCreateFunctions = 1 << 3;
constexpr u16 kShowList = 1 << 4;
constexpr u16 kNumberSlots = 1 << 5;
constexpr const char* kShowClassesAction = "ida-rtti:show-classes";
constexpr const char* kSharedToolbar = "AnalysisToolBar";
constexpr const char* kOwnToolbar = "IdaRttiToolBar";

class Plugin;

class ShowClassesHandler final : public action_handler_t {
public:
    explicit ShowClassesHandler(Plugin& plugin);

    i32 idaapi activate(action_activation_ctx_t* context) override;
    action_state_t idaapi update(action_update_ctx_t* context) override;

private:
    Plugin& m_plugin;
};

class Plugin final : public plugmod_t {
public:
    Plugin();
    Plugin(const Plugin&) = delete;
    Plugin& operator=(const Plugin&) = delete;
    ~Plugin() override;

    bool idaapi run(size_t argument) override;
    void ShowClasses();

private:
    void InstallButton();

    ShowClassesHandler m_handler{*this};
    i32 m_icon = -1;
    bool m_registered = false;
    bool m_ownsToolbar = false;
};

ShowClassesHandler::ShowClassesHandler(Plugin& plugin)
    : m_plugin(plugin) {}

i32 idaapi ShowClassesHandler::activate(action_activation_ctx_t*) {
    m_plugin.ShowClasses();
    return 0;
}

action_state_t idaapi ShowClassesHandler::update(action_update_ctx_t*) {
    return AST_ENABLE_ALWAYS;
}

Plugin::Plugin() {
    if (is_idaq()) {
        InstallButton();
    }
}

Plugin::~Plugin() {
    if (m_registered) {
        unregister_action(kShowClassesAction);
    }

    if (m_ownsToolbar) {
        delete_toolbar(kOwnToolbar);
    }

    if (m_icon > 0) {
        free_custom_icon(m_icon);
    }
}

void Plugin::InstallButton() {
    m_icon = load_custom_icon(kIconPng.data(), static_cast<u32>(kIconPng.size()), "png");

    const action_desc_t action = ACTION_DESC_LITERAL_PLUGMOD(
        kShowClassesAction,
        "RTTI classes",
        &m_handler,
        this,
        nullptr,
        "Show the classes recovered from RTTI, scanning the database if it has no saved results",
        m_icon
    );
    m_registered = register_action(action);

    if (!m_registered) {
        return;
    }

    if (!attach_action_to_toolbar(kSharedToolbar, kShowClassesAction)) {
        m_ownsToolbar = create_toolbar(kOwnToolbar, "IDA RTTI");
        attach_action_to_toolbar(kOwnToolbar, kShowClassesAction);
    }

    attach_action_to_menu("View/Open subviews/", kShowClassesAction, SETMENU_APP);
}

void Plugin::ShowClasses() {
    std::optional<std::vector<ClassRow>> rows = cache::Load();

    if (!rows) {
        run(0);
        return;
    }

    if (rows->empty()) {
        if (ask_yn(ASKBTN_YES, "The last RTTI scan found no classes.\nScan again?") == ASKBTN_YES) {
            run(0);
        }

        return;
    }

    ShowClassList(std::move(*rows));
}

bool AskOptions(u16& options) {
    constexpr const char* kForm = "IDA RTTI\n"
                                  "\n"
                                  "Recover C++ classes from MSVC and Itanium (GCC, Clang) RTTI.\n"
                                  "\n"
                                  "<Apply RTTI structure types:C>\n"
                                  "<Name RTTI objects and vtables:C>\n"
                                  "<Comment vtables with their class hierarchy:C>\n"
                                  "<Create functions for vtable entries:C>\n"
                                  "<Show the class list:C>\n"
                                  "<Comment vtable slots with their index and offset:C>>\n";

    return ask_form(kForm, &options) == ASKBTN_YES;
}

bool WaitForAnalysis(bool interactive) {
    if (auto_is_ok()) {
        return true;
    }

    if (!interactive) {
        auto_wait();
        return true;
    }

    switch (ask_yn(ASKBTN_YES,
                   "Auto-analysis has not finished yet.\n"
                   "Wait for it before scanning for RTTI?")) {
    case ASKBTN_YES:
        auto_wait();
        return true;
    case ASKBTN_NO:
        return true;
    default:
        return false;
    }
}

ScanOutcome ScanAndAnnotate(u16 options, ScanResult& result) {
    replace_wait_box("Reading segments");
    const Image image = Image::Capture();

    replace_wait_box("Scanning for MSVC RTTI");

    if (msvc::Scan(image, result) == ScanOutcome::Cancelled) {
        return ScanOutcome::Cancelled;
    }

    replace_wait_box("Scanning for Itanium RTTI");

    if (itanium::Scan(image, result) == ScanOutcome::Cancelled) {
        return ScanOutcome::Cancelled;
    }

    replace_wait_box("Annotating %" FMT_Z " classes and %" FMT_Z " vtables",
                     result.classes.size(),
                     result.vtables.size());

    return Annotate(image,
                    result,
                    AnnotateOptions{
                        .applyTypes = (options & kApplyTypes) != 0,
                        .applyNames = (options & kApplyNames) != 0,
                        .addComments = (options & kAddComments) != 0,
                        .numberSlots = (options & kNumberSlots) != 0,
                        .createFunctions = (options & kCreateFunctions) != 0,
                    });
}

void Report(const ScanResult& result) {
    usize msvc = 0;
    usize itanium = 0;

    for (const ClassInfo& info : result.classes) {
        if (info.isExternal) {
            continue;
        }

        ++(info.abi == Abi::Msvc ? msvc : itanium);
    }

    msg("IDA RTTI: %" FMT_Z " MSVC classes, %" FMT_Z " Itanium classes, %" FMT_Z " vtables\n",
        msvc,
        itanium,
        result.vtables.size());
}

bool idaapi Plugin::run(size_t argument) {
    const bool interactive = argument == 0 && !batch;
    u16 options =
        kApplyTypes | kApplyNames | kAddComments | kCreateFunctions | kShowList | kNumberSlots;

    if (interactive && !AskOptions(options)) {
        return true;
    }

    if (!WaitForAnalysis(interactive)) {
        return true;
    }

    ScanResult result;
    show_wait_box("Scanning for RTTI");
    const ScanOutcome outcome = ScanAndAnnotate(options, result);
    hide_wait_box();

    if (outcome == ScanOutcome::Cancelled) {
        msg("IDA RTTI: cancelled\n");
        return true;
    }

    Report(result);

    std::vector<ClassRow> rows = BuildClassRows(result);
    cache::Save(rows);

    if (interactive && (options & kShowList) != 0 && !rows.empty()) {
        ShowClassList(std::move(rows));
    }

    return true;
}

plugmod_t* idaapi Init() {
    if (PH.id != PLFM_386 || !inf_is_64bit()) {
        return nullptr;
    }

    return new Plugin;
}

}
}

plugin_t PLUGIN = {
    IDP_INTERFACE_VERSION,
    PLUGIN_MULTI,
    rtti::Init,
    nullptr,
    nullptr,
    "Recovers C++ classes from MSVC and Itanium RTTI",
    "Scans the database for MSVC and Itanium (GCC, Clang) RTTI, applies structure types,\n"
    "names type descriptors, locators and vtables, and lists the recovered classes.\n"
    "Run with argument 1 to scan non-interactively with every option enabled.",
    "IDA RTTI",
    nullptr,
};
