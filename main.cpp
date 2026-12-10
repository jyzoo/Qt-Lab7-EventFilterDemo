#include <QApplication>
#include <QAction>
#include <QCoreApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QContextMenuEvent>
#include <QDragEnterEvent>
#include <QFile>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QInputMethodEvent>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMimeData>
#include <QMenu>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QShortcut>
#include <QDropEvent>
#include <QVBoxLayout>
#include <QWidget>
#include <functional>

class NumericLineEdit final : public QLineEdit {
    Q_OBJECT
public:
    explicit NumericLineEdit(QWidget *parent = nullptr) : QLineEdit(parent) { setAcceptDrops(true); }
    static bool digitsOnly(const QString &text) {
        for (const QChar ch : text) if (!ch.isDigit()) return false;
        return true;
    }
protected:
    void dragEnterEvent(QDragEnterEvent *event) override {
        if (event->mimeData()->hasText() && digitsOnly(event->mimeData()->text())) event->acceptProposedAction();
        else event->ignore();
    }
    void dropEvent(QDropEvent *event) override {
        const QString text = event->mimeData()->text();
        if (digitsOnly(text)) insert(text); else event->ignore();
    }
    void contextMenuEvent(QContextMenuEvent *event) override {
        QMenu menu(this);
        QAction *undoAction = menu.addAction(tr("Отменить")); undoAction->setEnabled(isUndoAvailable());
        QAction *redoAction = menu.addAction(tr("Повторить")); redoAction->setEnabled(isRedoAvailable());
        menu.addSeparator();
        QAction *cutAction = menu.addAction(tr("Вырезать")); cutAction->setEnabled(hasSelectedText());
        QAction *copyAction = menu.addAction(tr("Копировать")); copyAction->setEnabled(hasSelectedText());
        QAction *pasteAction = menu.addAction(tr("Вставить"));
        pasteAction->setEnabled(digitsOnly(QApplication::clipboard()->text()));
        QAction *selectAction = menu.addAction(tr("Выделить всё"));
        QAction *chosen = menu.exec(event->globalPos());
        if (chosen == undoAction) undo(); else if (chosen == redoAction) redo();
        else if (chosen == cutAction) cut(); else if (chosen == copyAction) copy();
        else if (chosen == pasteAction) insert(QApplication::clipboard()->text());
        else if (chosen == selectAction) selectAll();
    }
};

class DigitFilter final : public QObject {
    Q_OBJECT
public:
    explicit DigitFilter(QObject *parent = nullptr) : QObject(parent) {}
    std::function<void(const QString &)> log;
protected:
    bool eventFilter(QObject *watched, QEvent *event) override {
        if (event->type() == QEvent::InputMethod) {
            const auto *input = static_cast<QInputMethodEvent *>(event);
            if (NumericLineEdit::digitsOnly(input->commitString())) return false;
            if (log) log(tr("[BLOCK] запрещён ввод через метод ввода"));
            return true;
        }
        if (event->type() != QEvent::KeyPress) return false;
        auto *key = static_cast<QKeyEvent *>(event);
        auto *edit = qobject_cast<QLineEdit *>(watched);
        if (!edit) return false;
        if (key->matches(QKeySequence::Paste)) {
            if (NumericLineEdit::digitsOnly(QApplication::clipboard()->text())) return false;
            if (log) log(tr("[BLOCK] вставка из буфера содержит недопустимые символы"));
            return true;
        }
        const bool command = key->modifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier);
        if (command || key->key() == Qt::Key_Backspace || key->key() == Qt::Key_Delete ||
            key->key() == Qt::Key_Left || key->key() == Qt::Key_Right || key->key() == Qt::Key_Home ||
            key->key() == Qt::Key_End || key->key() == Qt::Key_Tab || key->key() == Qt::Key_Return ||
            key->key() == Qt::Key_Enter || key->key() == Qt::Key_Escape) return false;
        if (key->text().isEmpty()) return false;
        if (!key->text().isEmpty() && NumericLineEdit::digitsOnly(key->text())) return false;
        if (log) log(tr("[BLOCK] запрещён ввод: %1").arg(key->text()));
        return true;
    }
};

class MainWindow final : public QMainWindow {
    Q_OBJECT
public:
    MainWindow() {
        auto *central = new QWidget;
        auto *layout = new QVBoxLayout(central);
        layout->addWidget(new QLabel(tr("Числовое поле (фильтр можно отключать):")));
        numeric_ = new NumericLineEdit; numeric_->setPlaceholderText(tr("Только цифры"));
        layout->addWidget(numeric_);
        layout->addWidget(new QLabel(tr("Обычное текстовое поле для сравнения:")));
        plain_ = new QLineEdit; plain_->setPlaceholderText(tr("Любой текст")); layout->addWidget(plain_);
        auto *row = new QHBoxLayout;
        toggle_ = new QPushButton(tr("Снять фильтр"));
        auto *clear = new QPushButton(tr("Очистить поля (Ctrl+N)"));
        auto *find = new QPushButton(tr("Найти (Ctrl+F)"));
        row->addWidget(toggle_); row->addWidget(clear); row->addWidget(find); layout->addLayout(row);
        log_ = new QPlainTextEdit; log_->setReadOnly(true); log_->setMaximumBlockCount(1000);
        layout->addWidget(new QLabel(tr("Журнал событий:"))); layout->addWidget(log_);
        setCentralWidget(central); resize(580, 520); setWindowTitle(tr("EventFilterDemo — фильтр событий"));

        digitFilter_ = new DigitFilter(this);
        digitFilter_->log = [this](const QString &line) { appendLog(line); };
        numeric_->installEventFilter(digitFilter_);
        connect(toggle_, &QPushButton::clicked, this, [this] {
            if (filterInstalled_) { numeric_->removeEventFilter(digitFilter_); filterInstalled_ = false; toggle_->setText(tr("Установить фильтр")); appendLog(tr("[FILTER] снят с числового поля")); }
            else { numeric_->installEventFilter(digitFilter_); filterInstalled_ = true; toggle_->setText(tr("Снять фильтр")); appendLog(tr("[FILTER] установлен на числовое поле")); }
        });
        connect(clear, &QPushButton::clicked, this, &MainWindow::clearFields);
        connect(find, &QPushButton::clicked, this, &MainWindow::findText);
        auto *saveShortcut = new QShortcut(QKeySequence::Save, this);
        saveShortcut->setContext(Qt::ApplicationShortcut);
        connect(saveShortcut, &QShortcut::activated, this, &MainWindow::saveSession);
        auto *newShortcut = new QShortcut(QKeySequence::New, this);
        newShortcut->setContext(Qt::ApplicationShortcut);
        connect(newShortcut, &QShortcut::activated, this, &MainWindow::clearFields);
        qApp->installEventFilter(this);
    }
    ~MainWindow() override { qApp->removeEventFilter(this); }
protected:
    bool eventFilter(QObject *watched, QEvent *event) override {
        if (event->type() == QEvent::KeyPress) {
            auto *key = static_cast<QKeyEvent *>(event);
            if ((key->modifiers() & Qt::ControlModifier) && key->key() == Qt::Key_F) {
                appendLog(tr("[HOTKEY] Ctrl+F; объект: %1").arg(watched->objectName().isEmpty() ? watched->metaObject()->className() : watched->objectName()));
                findText(); return true;
            }
        }
        if (event->type() == QEvent::MouseButtonPress) {
            auto *mouse = static_cast<QMouseEvent *>(event);
            appendLog(tr("[MOUSE] нажатие, глобальные координаты (%1, %2)").arg(mouse->globalPosition().toPoint().x()).arg(mouse->globalPosition().toPoint().y()));
        }
        return false;
    }
    void closeEvent(QCloseEvent *event) override {
        const auto answer = QMessageBox::question(this, tr("Подтверждение"), tr("Закрыть приложение?"), QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
        if (answer == QMessageBox::Yes) { appendLog(tr("[EVENT] closeEvent: accept()")); event->accept(); }
        else { appendLog(tr("[EVENT] closeEvent: ignore()")); event->ignore(); }
    }
private slots:
    void saveSession() {
        QFile file(QCoreApplication::applicationDirPath() + "/session.txt");
        if (!file.open(QIODevice::WriteOnly | QIODevice::Text)) { QMessageBox::warning(this, tr("Ошибка"), file.errorString()); return; }
        file.write((numeric_->text() + "\n" + plain_->text() + "\n").toUtf8());
        appendLog(tr("[HOTKEY] Ctrl+S — сессия сохранена: %1").arg(file.fileName()));
    }
    void clearFields() { numeric_->clear(); plain_->clear(); appendLog(tr("[HOTKEY] Ctrl+N — поля очищены")); }
    void findText() {
        bool ok = false;
        const QString needle = QInputDialog::getText(this, tr("Поиск"), tr("Искать в текстовом поле:"), QLineEdit::Normal, {}, &ok);
        if (ok) { const bool found = plain_->text().contains(needle, Qt::CaseInsensitive); QMessageBox::information(this, tr("Поиск"), found ? tr("Строка найдена") : tr("Строка не найдена")); }
    }
private:
    void appendLog(const QString &line) { log_->appendPlainText(line); }
    NumericLineEdit *numeric_;
    QLineEdit *plain_;
    QPlainTextEdit *log_;
    QPushButton *toggle_;
    DigitFilter *digitFilter_;
    bool filterInstalled_ = true;
};

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);
    MainWindow window; window.show();
    return app.exec();
}

#include "main.moc"
