#include "gui/main_window.hpp"
#include "gui/inspector.hpp"

#include <QAction>
#include <QApplication>
#include <QComboBox>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QMessageBox>
#include <QPalette>
#include <QStatusBar>
#include <QTableWidget>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <numeric>
#include <unordered_set>

namespace marc {
namespace {

std::filesystem::path localPath(const QString& path)
{
    return QFile::encodeName(path).toStdString();
}

QString displayName(const std::string& name)
{
    return QFile::decodeName(QByteArray::fromStdString(name));
}

QString bytesText(std::uint64_t value)
{
    return QStringLiteral("%1 B").arg(QLocale().toString(static_cast<qulonglong>(value)));
}

QString methodText(Method method)
{
    const auto label = methodName(method);
    return QString::fromLatin1(label.data(), label.size());
}

QString ratioText(std::uint64_t packed, std::uint64_t original)
{
    return original ? QStringLiteral("%1%").arg(100.0 * packed / original, 0, 'f', 1)
                    : QStringLiteral("n/a");
}

QString elapsedText(const QElapsedTimer& timer)
{
    return QStringLiteral("%1 ms").arg(timer.nsecsElapsed() / 1'000'000.0, 0, 'f', 1);
}

} // namespace

QPalette readableSelection(QPalette palette)
{
    const auto luminance = [](const QColor& color) {
        const auto linear = [](double channel) {
            return channel <= 0.04045 ? channel / 12.92 : std::pow((channel + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * linear(color.redF()) + 0.7152 * linear(color.greenF())
               + 0.0722 * linear(color.blueF());
    };
    for (const auto group : {QPalette::Active, QPalette::Inactive}) {
        const auto background = luminance(palette.color(group, QPalette::Highlight));
        const auto foreground = luminance(palette.color(group, QPalette::HighlightedText));
        const auto ratio = (std::max(background, foreground) + 0.05)
                           / (std::min(background, foreground) + 0.05);
        if (ratio < 4.5) {
            const auto darkest = (background + 0.05) / 0.05;
            const auto lightest = 1.05 / (background + 0.05);
            palette.setColor(group, QPalette::HighlightedText, darkest >= lightest ? Qt::black : Qt::white);
        }
    }
    return palette;
}

MainWindow::MainWindow()
{
    setWindowTitle(QStringLiteral("Mini Archive Manager"));
    resize(965, 560);

    auto* toolbar = addToolBar(QStringLiteral("Archive actions"));
    toolbar->setObjectName(QStringLiteral("archiveToolbar"));
    toolbar->setMovable(false);
    toolbar->setFloatable(false);
    const auto button = [&](const QString& name, const QString& shortcut) {
        auto* action = toolbar->addAction(name);
        action->setShortcut(QKeySequence(shortcut));
        auto* widget = toolbar->widgetForAction(action);
        widget->setFocusPolicy(Qt::StrongFocus);
        widget->setCursor(Qt::PointingHandCursor);
        return action;
    };
    addAction_ = button(QStringLiteral("Add Files"), QStringLiteral("Ctrl+I"));
    createAction_ = button(QStringLiteral("Create Archive"), QStringLiteral("Ctrl+S"));
    openAction_ = button(QStringLiteral("Open Archive"), QStringLiteral("Ctrl+O"));
    toolbar->addSeparator();
    extractAction_ = button(QStringLiteral("Extract Selected"), QStringLiteral("Ctrl+E"));
    extractAllAction_ = button(QStringLiteral("Extract All"), QStringLiteral("Ctrl+Shift+E"));
    toolbar->addSeparator();
    inspectAction_ = button(QStringLiteral("Inspect"), QStringLiteral("Ctrl+K"));

    auto* contents = new QWidget;
    auto* layout = new QVBoxLayout(contents);
    layout->setContentsMargins(16, 12, 16, 10);
    layout->setSpacing(8);
    auto* top = new QHBoxLayout;
    heading_ = new QLabel;
    heading_->setTextFormat(Qt::PlainText);
    heading_->setMinimumWidth(0);
    heading_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    auto headingFont = heading_->font();
    headingFont.setBold(true);
    headingFont.setPointSizeF(headingFont.pointSizeF() + 2);
    heading_->setFont(headingFont);
    top->addWidget(heading_, 1);
    auto* methodLabel = new QLabel(QStringLiteral("Compression &method"));
    method_ = new QComboBox;
    method_->setObjectName(QStringLiteral("compressionMethod"));
    method_->setCursor(Qt::PointingHandCursor);
    for (const auto method : {Method::store, Method::huffman, Method::lz77, Method::hybrid}) {
        method_->addItem(methodText(method), static_cast<int>(method));
    }
    method_->setCurrentIndex(2);
    methodLabel->setBuddy(method_);
    top->addWidget(methodLabel);
    top->addWidget(method_);

    auto* levelLabel = new QLabel(QStringLiteral("Hash chain &level"));
    level_ = new QComboBox;
    level_->setObjectName(QStringLiteral("compressionLevel"));
    level_->setCursor(Qt::PointingHandCursor);
    level_->addItem(QStringLiteral("Fast (8)"), static_cast<int>(Level::fast));
    level_->addItem(QStringLiteral("Normal (64)"), static_cast<int>(Level::normal));
    level_->addItem(QStringLiteral("Best (256)"), static_cast<int>(Level::best));
    level_->setCurrentIndex(1);
    levelLabel->setBuddy(level_);
    top->addSpacing(8);
    top->addWidget(levelLabel);
    top->addWidget(level_);
    layout->addLayout(top);

    table_ = new QTableWidget(0, 5);
    table_->setObjectName(QStringLiteral("archiveTable"));
    table_->setAccessibleName(QStringLiteral("Archive files"));
    table_->setHorizontalHeaderLabels({QStringLiteral("Filename"), QStringLiteral("Original Size"),
                                       QStringLiteral("Compressed Size"), QStringLiteral("Compression Method"),
                                       QStringLiteral("Space Saved")});
    table_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table_->setAlternatingRowColors(true);
    table_->setShowGrid(false);
    table_->verticalHeader()->hide();
    table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
    layout->addWidget(table_, 1);
    totals_ = new QLabel;
    totals_->setObjectName(QStringLiteral("archiveTotals"));
    totals_->setWordWrap(true);
    totals_->setTextFormat(Qt::PlainText);
    layout->addWidget(totals_);
    setCentralWidget(contents);

    connect(addAction_, &QAction::triggered, this, &MainWindow::addFiles);
    connect(createAction_, &QAction::triggered, this, &MainWindow::create);
    connect(openAction_, &QAction::triggered, this, &MainWindow::open);
    connect(extractAction_, &QAction::triggered, this, [this] { extract(false); });
    connect(extractAllAction_, &QAction::triggered, this, [this] { extract(true); });
    connect(inspectAction_, &QAction::triggered, this, &MainWindow::inspect);
    connect(method_, &QComboBox::currentIndexChanged, this, &MainWindow::updateActions);
    connect(table_, &QTableWidget::itemSelectionChanged, this, &MainWindow::updateActions);
    refresh();
    statusBar()->showMessage(QStringLiteral("Ready"));
}

void MainWindow::updateActions()
{
    const auto method = static_cast<Method>(method_->currentData().toInt());
    addAction_->setEnabled(!busy_);
    openAction_->setEnabled(!busy_);
    inspectAction_->setEnabled(!busy_);
    createAction_->setEnabled(!busy_ && !sources_.empty());
    extractAction_->setEnabled(!busy_ && archive_ && table_->selectionModel()->hasSelection());
    extractAllAction_->setEnabled(!busy_ && archive_);
    method_->setEnabled(!busy_);
    level_->setEnabled(!busy_ && (method == Method::lz77 || method == Method::hybrid));
}

void MainWindow::refresh()
{
    heading_->setText(archive_ ? archiveName_ : QStringLiteral("Files to archive"));
    heading_->setToolTip(heading_->text());
    std::uint64_t totalOriginal = 0;
    std::uint64_t totalPacked = 0;
    const auto count = archive_ ? archive_->entries().size() : sources_.size();
    table_->clearContents();
    table_->setRowCount(static_cast<int>(count));
    for (std::size_t i = 0; i < count; ++i) {
        const auto put = [&](int column, const QString& text, bool numeric = false) {
            auto* item = new QTableWidgetItem(text);
            if (numeric) {
                item->setTextAlignment(Qt::AlignRight | Qt::AlignVCenter);
            }
            table_->setItem(static_cast<int>(i), column, item);
            return item;
        };
        if (archive_) {
            const auto& entry = archive_->entries()[i];
            totalOriginal += entry.originalSize;
            totalPacked += entry.compressedSize;
            put(0, displayName(entry.name))->setToolTip(displayName(entry.name));
            put(1, bytesText(entry.originalSize), true);
            put(2, bytesText(entry.compressedSize), true);
            put(3, methodText(entry.method));
            const double saved = entry.originalSize
                ? 100.0 * (entry.originalSize - entry.compressedSize) / entry.originalSize : 0.0;
            put(4, QStringLiteral("%1%").arg(saved, 0, 'f', 1), true)
                ->setToolTip(QStringLiteral("Compression ratio %1")
                                .arg(ratioText(entry.compressedSize, entry.originalSize)));
        } else {
            const auto& source = sources_[i];
            totalOriginal += source.size;
            put(0, displayName(source.name))->setToolTip(displayName(source.path.string()));
            put(1, bytesText(source.size), true);
        }
    }
    if (archive_) {
        totals_->setText(QStringLiteral("%1 files   ·   Original %2   ·   Compressed %3   ·   Ratio %4")
                         .arg(count).arg(bytesText(totalOriginal), bytesText(totalPacked),
                                         ratioText(totalPacked, totalOriginal)));
    } else if (count != 0) {
        totals_->setText(QStringLiteral("%1 files   ·   Original %2").arg(count).arg(bytesText(totalOriginal)));
    } else {
        totals_->setText(QStringLiteral("Add files to create an archive, or open a .marc file."));
    }
    updateActions();
}

void MainWindow::perform(const QString& title, const std::function<void()>& operation)
{
    busy_ = true;
    updateActions();
    statusBar()->showMessage(title + QStringLiteral("…"));
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
    QString problem;
    try {
        operation();
    } catch (const std::exception& error) {
        problem = QString::fromUtf8(error.what());
    }
    QApplication::restoreOverrideCursor();
    busy_ = false;
    updateActions();
    if (!problem.isEmpty()) {
        statusBar()->showMessage(title + QStringLiteral(" failed"));
        QMessageBox message(QMessageBox::Warning, windowTitle(), problem, QMessageBox::Ok, this);
        message.setTextFormat(Qt::PlainText);
        message.exec();
    }
}

void MainWindow::addFiles()
{
    const auto paths = QFileDialog::getOpenFileNames(this, QStringLiteral("Add files"));
    if (paths.isEmpty()) {
        return;
    }
    auto pending = sources_;
    std::unordered_set<std::string> names;
    std::uint64_t total = 0;
    for (const auto& source : pending) {
        names.insert(source.name);
        total += source.size;
    }
    QString problem;
    for (const auto& path : paths) {
        try {
            auto source = describeSource(localPath(path));
            if (pending.size() == maxEntries || source.size > maxTotalSize - total) {
                throw std::runtime_error("The selection exceeds the archive size or file count limit");
            }
            if (!names.insert(source.name).second) {
                throw std::runtime_error("A file with this name is already queued");
            }
            total += source.size;
            pending.push_back(std::move(source));
        } catch (const std::exception& error) {
            if (problem.isEmpty()) {
                problem = QStringLiteral("%1\n%2").arg(path, QString::fromUtf8(error.what()));
            }
        }
    }
    const auto added = pending.size() - sources_.size();
    if (added != 0) {
        sources_ = std::move(pending);
        archive_.reset();
        refresh();
    }
    statusBar()->showMessage(QStringLiteral("%1 files added").arg(added));
    if (!problem.isEmpty()) {
        QMessageBox message(QMessageBox::Warning, QStringLiteral("Some files could not be added"),
                            problem, QMessageBox::Ok, this);
        message.setTextFormat(Qt::PlainText);
        message.exec();
    }
}

void MainWindow::create()
{
    auto path = QFileDialog::getSaveFileName(this, QStringLiteral("Create archive"), {},
                                           QStringLiteral("MARC archives (*.marc)"), nullptr,
                                           QFileDialog::DontConfirmOverwrite);
    if (path.isEmpty()) {
        return;
    }
    if (!path.endsWith(QStringLiteral(".marc"), Qt::CaseInsensitive)) {
        path += QStringLiteral(".marc");
    }
    const auto method = static_cast<Method>(method_->currentData().toInt());
    const auto level = static_cast<Level>(level_->currentData().toInt());
    perform(QStringLiteral("Creating archive"), [&] {
        QElapsedTimer timer;
        timer.start();
        createArchive(localPath(path), sources_, method, {Finder::hashChain, level},
                      [&](std::size_t index, std::size_t total) {
            statusBar()->showMessage(QStringLiteral("Compressing file %1 of %2").arg(index + 1).arg(total));
            QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
        });
        archive_ = std::make_unique<Archive>(localPath(path));
        archiveName_ = QFileInfo(path).fileName();
        sources_.clear();
        refresh();
        statusBar()->showMessage(QStringLiteral("Archive created in %1").arg(elapsedText(timer)));
    });
}

void MainWindow::open()
{
    const auto path = QFileDialog::getOpenFileName(this, QStringLiteral("Open archive"), {},
                                                  QStringLiteral("MARC archives (*.marc);;All files (*)"));
    if (path.isEmpty()) {
        return;
    }
    perform(QStringLiteral("Opening archive"), [&] {
        QElapsedTimer timer;
        timer.start();
        archive_ = std::make_unique<Archive>(localPath(path));
        archiveName_ = QFileInfo(path).fileName();
        sources_.clear();
        refresh();
        statusBar()->showMessage(QStringLiteral("Archive opened in %1").arg(elapsedText(timer)));
    });
}

std::vector<std::size_t> MainWindow::selection() const
{
    std::vector<std::size_t> rows;
    for (const auto& row : table_->selectionModel()->selectedRows()) {
        rows.push_back(static_cast<std::size_t>(row.row()));
    }
    std::ranges::sort(rows);
    return rows;
}

void MainWindow::extract(bool all)
{
    auto rows = selection();
    if (all) {
        rows.resize(archive_->entries().size());
        std::iota(rows.begin(), rows.end(), 0);
    }
    const auto directory = QFileDialog::getExistingDirectory(this, QStringLiteral("Extract files to"));
    if (directory.isEmpty() || rows.empty()) {
        return;
    }
    perform(QStringLiteral("Extracting files"), [&] {
        QElapsedTimer timer;
        timer.start();
        archive_->extract(rows, localPath(directory), [&](std::size_t index, std::size_t total) {
            statusBar()->showMessage(QStringLiteral("Extracting file %1 of %2").arg(index + 1).arg(total));
            QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
        });
        statusBar()->showMessage(QStringLiteral("Extracted %1 files in %2").arg(rows.size()).arg(elapsedText(timer)));
    });
}

void MainWindow::inspect()
{
    std::optional<InspectorSample> sample;
    const auto rows = selection();
    if (!rows.empty()) {
        perform(QStringLiteral("Reading sample"), [&] {
            const auto row = rows.front();
            if (archive_) {
                auto bytes = archive_->read(row);
                bytes.resize(std::min(bytes.size(), Inspector::sampleLimit));
                sample = InspectorSample{std::move(bytes), displayName(archive_->entries()[row].name)};
            } else {
                sample = InspectorSample{readSample(sources_[row].path, Inspector::sampleLimit),
                                         displayName(sources_[row].name)};
            }
            statusBar()->showMessage(QStringLiteral("Sample loaded"));
        });
        if (!sample) {
            return;
        }
    }
    Inspector dialog(std::move(sample), static_cast<Level>(level_->currentData().toInt()), this);
    dialog.exec();
}

} // namespace marc
