#include <EasyGameEngine.h>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace EGEFramework;
namespace {
#define CHECK(expr) do { if (!(expr)) throw std::runtime_error("line " + std::to_string(__LINE__) + ": " #expr); } while (false)
template<class F> void rejects(F f) {
    try { f(); } catch (const std::exception&) { return; }
    throw std::runtime_error("expected input rejection");
}
EGE::Bytes xml(std::string_view text) { return {text.begin(), text.end()}; }
void dialogCases() {
    FResourceManager r;
    r.storage.MountMemory({{"demo.dlg", xml(R"(<root><scene name="demo" ui="overlay">
        <macro id="header"><waitui name="skip" pageid="end"/><showui name="label"/></macro>
        <page id="start"><macro id="header"/><changetext name="label" text="hello" custom="x"/>
            <waitui name="next" pageid="2.1"/><waitui name="skip" pageid="end"/></page>
        <page id="2.1"><sound delay="3"/><waitui name="a" pageid="end" autopass="40"/>
            <waitui name="b" pageid="3" autopass="10"/></page>
        <page id="3"><showui name="details" delay="4"/><waitui name="close" pageid="end"/></page>
        <page id="end" finish="1"><stopparticle/></page>
        </scene></root>)")}});
    auto dialog = FDialog::Load(r, "demo.dlg");
    CHECK(dialog.Name() == "demo" && dialog.UI() == "overlay" && dialog.Pages().size() == 4);
    std::vector<std::string> events;
    dialog.SetEventCallback([&](std::string_view id, const FDialogEvent& event) {
        events.push_back(std::string(id) + "/" + event.type);
        if (event.type == "changetext") CHECK(event.attributes.at("custom") == "x");
    });
    dialog.Play();
    CHECK(events.size() == 5 && events.at(2) == "start/changetext");
    dialog.Tick(100000);
    CHECK(dialog.IsPlaying() && !dialog.SignalUI("close"));
    CHECK(dialog.SignalUI("next") && dialog.CurrentPage()->id == "2.1");
    dialog.Tick(2); CHECK(!dialog.SignalUI("a"));
    dialog.Tick(14); CHECK(dialog.CurrentPage()->id == "3" && events.back() == "2.1/waitui");
    dialog.Tick(1); CHECK(events.back() == "3/waitui");
    CHECK(!dialog.SignalUI("skip") && dialog.SignalUI("close"));
    CHECK(events.back() == "end/stopparticle" && dialog.IsFinished() && !dialog.CurrentPage());
    dialog.Play(); CHECK(dialog.SignalUI("skip") && dialog.IsFinished());
    dialog.Reset(); CHECK(!dialog.IsFinished() && !dialog.IsPlaying() && !dialog.SignalUI());
    dialog.Play(); CHECK(dialog.SignalUI("next")); dialog.Tick(3);
    CHECK(dialog.SignalUI("a") && dialog.IsFinished());
    for (auto source : {R"(<scene/>)", R"(<scene><page id="x"/><page id="x"/></scene>)",
        R"(<scene><page id="x"><macro id="q"/></page><macro id="q"><macro id="q"/></macro></scene>)",
        R"(<scene><page id="x"><waitui name="a" pageid="bad"/></page></scene>)",
        R"(<scene><page id="x"><waitui name="a" pageid="x" autopass="3x"/></page></scene>)",
        R"(<scene><page id="x"><event delay="4294967295"/><event delay="1"/></page></scene>)"})
        rejects([&] { FDialog::Load(*EGE::ParseXML(xml(source))); });
    auto loop = FDialog::Load(*EGE::ParseXML(xml(R"(<scene><page id="x"><waitui name="a" pageid="x"/></page></scene>)")));
    loop.Play(); CHECK(loop.SignalUI() && loop.IsPlaying());
    auto cycle = FDialog::Load(*EGE::ParseXML(xml(R"(<scene><page id="loop"><waitui name="again" pageid="loop" autopass="1"/></page></scene>)")));
    int calls = 0;
    cycle.SetEventCallback([&, count = 0](auto, const auto&) mutable {
        calls = ++count;
        if (count == 1) {
            rejects([&] { cycle.SignalUI(); });
            rejects([&] { cycle.Reset(); });
            rejects([&] { cycle.SetEventCallback({}); });
        }
    });
    cycle.Play(); cycle.Tick(3); CHECK(calls == 4);
    rejects([&] { cycle.Tick(5000); });
    cycle.Reset(); CHECK(!cycle.IsPlaying());
}
void triggers() {
    using Outcome = FDialogScript::Outcome;
    FResourceManager r;
    r.storage.MountMemory({{"demo.sdg", xml(R"(<root><dialogscript name="demo">
        <time time="10"><chat chatbox="2" duration="30"><text text="go"/></chat></time>
        <percentage_distance distance="0.5"><chat><text_lose text="behind"/><text_win text="ahead"/></chat></percentage_distance>
        <distance distance="50"><chat><text text="marker"/></chat></distance>
        </dialogscript></root>)")}});
    const auto script = FDialogScript::Load(r, "demo.sdg");
    CHECK(script.Triggers().size() == 3 && script.Triggers()[0].chat.durationMs == 30);
    CHECK(script.Evaluate(9, 49).empty());
    CHECK(script.Evaluate(10, 50, Outcome::Win) == (std::vector<std::size_t>{0,2}));
    CHECK(script.Evaluate(10, 49, Outcome::Lose, .5) == (std::vector<std::size_t>{0,1}));
    CHECK(script.Evaluate(0, 0, Outcome::Any, .99).empty());
    CHECK(script.Text(1, Outcome::Win) == "ahead" && script.Text(1, Outcome::Lose) == "behind");
    rejects([&] { script.Evaluate(0, 0, Outcome::Any, 1.1); });
    rejects([&] { script.Evaluate(0, std::numeric_limits<double>::quiet_NaN()); });
    rejects([] { FDialogScript::Load(*EGE::ParseXML(xml(R"(<dialogscript><time time="nan"><chat><text text="oops"/></chat></time></dialogscript>)"))); });
}
}
int main() try {
    dialogCases(); triggers();
    std::cout << "Dialog pages, event timing, branches and chat triggers passed\n";
} catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
