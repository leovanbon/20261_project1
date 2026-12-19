#include "gui/inspector.hpp"
#include "gui/main_window.hpp"

#include <QApplication>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStatusBar>
#include <QTabBar>
#include <QTabWidget>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>
#include <QToolBar>
#include <QTreeWidget>

#include <iostream>
#include <stdexcept>

namespace {

void require(bool condition, const char* message)
{
    if (!condition) {
        throw std::runtime_error(message);
    }
}

template<class Widget>
Widget* child(QWidget& parent, const char* name)
{
    auto* result = parent.findChild<Widget*>(QString::fromLatin1(name));
    require(result, name);
    return result;
}

void click(QWidget* widget)
{
    require(widget->isVisible() && widget->isEnabled(), "Control is hidden or disabled");
    QTest::mouseClick(widget, Qt::LeftButton);
}

QWidget* tool(marc::MainWindow& window, const QString& name)
{
    auto* toolbar = child<QToolBar>(window, "archiveToolbar");
    for (auto* action : toolbar->actions()) {
        if (action->text() == name) {
            return toolbar->widgetForAction(action);
        }
    }
    throw std::runtime_error("Archive action not found");
}

template<class Dialog, class Trigger, class Verify>
void modal(Trigger trigger, Verify verify, bool opensAfterIO = false)
{
    std::exception_ptr error;
    bool found = false;
    QTimer timer;
    QObject::connect(&timer, &QTimer::timeout, [&] {
        if (auto* active = QApplication::activeModalWidget()) {
            if (auto* dialog = dynamic_cast<Dialog*>(active)) {
                found = true;
                timer.stop();
                try {
                    verify(*dialog);
                } catch (...) {
                    error = std::current_exception();
                    dialog->reject();
                }
            } else if (!opensAfterIO) {
                timer.stop();
                QMetaObject::invokeMethod(active, "reject");
            }
        }
    });
    timer.start(5);
    trigger();
    if (error) {
        std::rethrow_exception(error);
    }
    require(found, "Expected dialog did not open");
}

void fileChoice(QFileDialog& dialog, const QString& directory, const QStringList& paths)
{
    dialog.setDirectory(directory);
    auto* edit = child<QLineEdit>(dialog, "fileNameEdit");
    if (paths.size() == 1) {
        edit->setText(paths.front());
    } else {
        edit->setText(QStringLiteral("\"%1\"").arg(paths.join(QStringLiteral("\" \""))));
    }
    auto* box = child<QDialogButtonBox>(dialog, "buttonBox");
    auto* button = box->button(dialog.acceptMode() == QFileDialog::AcceptSave
                                  ? QDialogButtonBox::Save : QDialogButtonBox::Open);
    require(button, "File dialog accept button missing");
    click(button);
    require(!dialog.isVisible(), "File dialog did not accept the chosen path");
}

void writeFile(const QString& path, const QByteArray& data)
{
    QFile file(path);
    require(file.open(QIODevice::WriteOnly) && file.write(data) == data.size(), "Fixture write failed");
}

QByteArray readFile(const QString& path)
{
    QFile file(path);
    require(file.open(QIODevice::ReadOnly), "Expected file was missing");
    return file.readAll();
}

void advance(QWidget& panel, const char* prefix)
{
    const auto name = QByteArray(prefix) + "Next";
    auto* next = child<QPushButton>(panel, name.constData());
    int clicks = 0;
    while (next->isEnabled()) {
        require(++clicks < 3000, "Replay failed to finish");
        click(next);
    }
}

void exerciseInspector(marc::Inspector& dialog, const QString& root)
{
    dialog.resize(760, 650);
    auto* tabs = child<QTabWidget>(dialog, "algorithmTabs");
    require(tabs->count() == 2 && tabs->currentIndex() == 0, "Inspector tabs");
    auto* label = child<QLabel>(dialog, "sampleSource");
    require(label->text().contains(QStringLiteral("alpha.txt")), "Selected file sample");
    auto* text = child<QLineEdit>(dialog, "sampleText");
    text->setText(QStringLiteral("ABABABAB"));
    click(child<QPushButton>(dialog, "useText"));
    require(label->text().contains(QStringLiteral("8 bytes")), "Manual text sample");

    auto* finder = child<QComboBox>(dialog, "matchFinder");
    click(finder);
    QTest::keyClick(finder, Qt::Key_End);
    QTest::keyClick(finder, Qt::Key_Return);
    require(finder->currentIndex() == 1, "Brute Force picker");
    auto* comparison = child<QTableWidget>(dialog, "matchComparison");
    require(comparison->item(1, 1)->text().toInt() > comparison->item(0, 1)->text().toInt(),
            "Full-sample strategy counters");
    auto* lzStage = child<QLabel>(dialog, "lzStage");
    click(child<QPushButton>(dialog, "lzNext"));
    require(lzStage->text().startsWith(QStringLiteral("Emit")), "LZ77 Next");
    click(child<QPushButton>(dialog, "lzPrevious"));
    require(lzStage->text().startsWith(QStringLiteral("Search")), "LZ77 Previous");
    advance(dialog, "lz");
    require(child<QPlainTextEdit>(dialog, "lzTokens")->toPlainText().contains(QStringLiteral("distance 2")),
            "LZ77 token output");
    click(child<QPushButton>(dialog, "lzReset"));
    click(finder);
    QTest::keyClick(finder, Qt::Key_Home);
    QTest::keyClick(finder, Qt::Key_Return);
    require(finder->currentIndex() == 0, "Hash Chain picker");
    advance(dialog, "lz");
    require(lzStage->text().contains(QStringLiteral("complete")), "Hash Chain reaches final step");

    QTest::mouseClick(tabs->tabBar(), Qt::LeftButton, Qt::NoModifier, tabs->tabBar()->tabRect(1).center());
    require(tabs->currentIndex() == 1, "Huffman tab");
    auto* huffStage = child<QLabel>(dialog, "huffmanStage");
    click(child<QPushButton>(dialog, "huffmanNext"));
    require(huffStage->text().startsWith(QStringLiteral("Select")), "Huffman Next");
    click(child<QPushButton>(dialog, "huffmanPrevious"));
    require(huffStage->text().startsWith(QStringLiteral("Queue")), "Huffman Previous");
    advance(dialog, "huffman");
    require(child<QPlainTextEdit>(dialog, "huffmanBits")->toPlainText() == QStringLiteral("01010101"),
            "Huffman final bitstream");
    auto* tree = child<QTreeWidget>(dialog, "huffmanTree");
    tree->setCurrentItem(tree->topLevelItem(0));
    tree->setFocus();
    QTest::keyClick(tree, Qt::Key_Left);
    require(!tree->topLevelItem(0)->isExpanded(), "Huffman tree collapse");
    QTest::keyClick(tree, Qt::Key_Right);
    require(tree->topLevelItem(0)->isExpanded(), "Huffman tree expand");
    click(child<QPushButton>(dialog, "huffmanReset"));

    modal<QFileDialog>([&] { click(child<QPushButton>(dialog, "loadSample")); },
                      [&](QFileDialog& chooser) { fileChoice(chooser, root, {QStringLiteral("beta.bin")}); });
    require(label->text().contains(QStringLiteral("beta.bin")), "External binary sample");
    text->clear();
    text->setFocus();
    QTest::keyClick(text, Qt::Key_Return);
    require(label->text().contains(QStringLiteral("0 bytes")) && huffStage->text() == QStringLiteral("Empty input"),
            "Keyboard submit and empty sample");
    QTest::keyClick(text, Qt::Key_Tab);
    require(dialog.focusWidget() != text, "Keyboard focus traverses the inspector");
    QTest::keyClick(&dialog, Qt::Key_Escape);
    require(!dialog.isVisible(), "Escape closes inspector");
}

void desktopFlow()
{
    QTemporaryDir temporary;
    require(temporary.isValid(), "Temporary fixture directory");
    const QString root = temporary.path();
    const QByteArray alpha(130, 'A');
    const QByteArray beta = QByteArray::fromHex("00ff200101");
    writeFile(root + "/alpha.txt", alpha);
    writeFile(root + "/beta.bin", beta);
    writeFile(root + "/bad.marc", "Not an archive");
    require(QDir(root).mkdir(QStringLiteral("selected")) && QDir(root).mkdir(QStringLiteral("all")),
            "Could not create extraction directories");

    marc::MainWindow window;
    window.resize(760, 570);
    window.show();
    QTest::qWait(30);
    auto* table = child<QTableWidget>(window, "archiveTable");
    auto* totals = child<QLabel>(window, "archiveTotals");
    require(table->rowCount() == 0 && totals->text().startsWith(QStringLiteral("Add files")),
            "Empty archive view");
    require(!tool(window, "Create Archive")->isEnabled() && !tool(window, "Extract All")->isEnabled(),
            "Unavailable actions disabled");

    modal<QFileDialog>([&] { click(tool(window, "Add Files")); }, [&](QFileDialog& dialog) {
        fileChoice(dialog, root, {QStringLiteral("alpha.txt"), QStringLiteral("beta.bin")});
    });
    require(table->rowCount() == 2, "Add Files multi-selection");
    auto* method = child<QComboBox>(window, "compressionMethod");
    auto* level = child<QComboBox>(window, "compressionLevel");
    click(method);
    QTest::keyClick(method, Qt::Key_Home);
    QTest::keyClick(method, Qt::Key_Return);
    require(method->currentIndex() == 0 && !level->isEnabled(), "Store selection");
    click(method);
    QTest::keyClick(method, Qt::Key_End);
    QTest::keyClick(method, Qt::Key_Return);
    require(method->currentIndex() == 3 && level->isEnabled(), "Hybrid enables chain level");
    click(level);
    QTest::keyClick(level, Qt::Key_Home);
    QTest::keyClick(level, Qt::Key_Return);
    require(level->currentIndex() == 0, "Fast chain level");

    modal<QFileDialog>([&] { click(tool(window, "Create Archive")); }, [&](QFileDialog& dialog) {
        fileChoice(dialog, root, {QStringLiteral("demo")});
    });
    require(QFile::exists(root + "/demo.marc") && totals->text().contains(QStringLiteral("Ratio"))
            && window.statusBar()->currentMessage().contains(QStringLiteral("ms")), "Creation stats");
    require(table->item(0, 3)->text() == QStringLiteral("LZ77 + Huffman")
            && table->item(1, 3)->text() == QStringLiteral("Store"), "Effective methods in table");

    modal<QFileDialog>([&] { click(tool(window, "Open Archive")); }, [&](QFileDialog& dialog) {
        fileChoice(dialog, root, {QStringLiteral("demo.marc")});
    });
    require(window.statusBar()->currentMessage().startsWith(QStringLiteral("Archive opened")), "Open Archive");
    require(!tool(window, "Extract Selected")->isEnabled(), "Selection required");
    QTest::mouseClick(table->viewport(), Qt::LeftButton, Qt::NoModifier,
                      table->visualItemRect(table->item(0, 0)).center());
    require(tool(window, "Extract Selected")->isEnabled(), "Row selection enables extraction");
    modal<marc::Inspector>([&] { click(tool(window, "Inspect")); },
                          [&](marc::Inspector& inspector) { exerciseInspector(inspector, root); });
    modal<QFileDialog>([&] { click(tool(window, "Extract Selected")); }, [&](QFileDialog& dialog) {
        fileChoice(dialog, root, {QStringLiteral("selected")});
    });
    require(readFile(root + "/selected/alpha.txt") == alpha && !QFile::exists(root + "/selected/beta.bin"),
            "Extract Selected wrote the selected entry only");
    modal<QFileDialog>([&] { click(tool(window, "Extract All")); }, [&](QFileDialog& dialog) {
        fileChoice(dialog, root, {QStringLiteral("all")});
    });
    require(readFile(root + "/all/alpha.txt") == alpha && readFile(root + "/all/beta.bin") == beta,
            "Extract All wrote both entries");

    modal<QMessageBox>([&] {
        modal<QFileDialog>([&] { click(tool(window, "Extract All")); }, [&](QFileDialog& dialog) {
            fileChoice(dialog, root, {QStringLiteral("all")});
        });
    }, [](QMessageBox& message) {
        require(message.text().contains(QStringLiteral("already exists")), "Visible collision error");
        click(message.button(QMessageBox::Ok));
    }, true);
    modal<QMessageBox>([&] {
        modal<QFileDialog>([&] { click(tool(window, "Open Archive")); }, [&](QFileDialog& dialog) {
            fileChoice(dialog, root, {QStringLiteral("bad.marc")});
        });
    }, [](QMessageBox& message) {
        require(message.icon() == QMessageBox::Warning, "Visible malformed archive error");
        QTest::keyClick(&message, Qt::Key_Escape);
    }, true);
    require(table->rowCount() == 2, "Failed open keeps the active archive");
}

} // namespace

int main(int argc, char* argv[])
{
    QApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    if (app.arguments().contains(QStringLiteral("--dark"))) {
        QPalette dark(QColor("#383838"), QColor("#242424"));
        dark.setColor(QPalette::Base, QColor("#181818"));
        dark.setColor(QPalette::AlternateBase, QColor("#303030"));
        dark.setColor(QPalette::Text, Qt::white);
        dark.setColor(QPalette::WindowText, Qt::white);
        dark.setColor(QPalette::ButtonText, Qt::white);
        dark.setColor(QPalette::Highlight, QColor("#517bae"));
        dark.setColor(QPalette::HighlightedText, Qt::white);
        QApplication::setPalette(dark);
    }
    QApplication::setPalette(marc::readableSelection(QApplication::palette()));
    QTimer::singleShot(15'000, [] {
        std::cerr << "Desktop interaction timed out\n";
        std::exit(1);
    });
    try {
        desktopFlow();
    } catch (const std::exception& problem) {
        std::cerr << problem.what() << '\n';
        return 1;
    }
}
