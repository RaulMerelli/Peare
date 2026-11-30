#pragma once

#include <QDialog>
#include <QJsonObject>
#include <QString>

#include <functional>

class QCheckBox;
class QCloseEvent;
class QComboBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QThread;
class QTreeWidget;
class QTabWidget;

struct SearchLocation {
    QString sourcePath;
    QString folderPath;
    bool local = false;
    QString password;
    QByteArray privateKey;
    QString keyPassphrase;
};

class SearchDialog final : public QDialog {
public:
    explicit SearchDialog(SearchLocation location, QWidget* parent = nullptr);
    ~SearchDialog() override;
    void reject() override;

    std::function<void(const QJsonObject&)> locationRequested;

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void startSearch();
    void stopSearch();
    void goToResult();
    SearchLocation location_;
    QLineEdit* name_ = nullptr;
    QLineEdit* content_ = nullptr;
    QComboBox* scope_ = nullptr;
    QComboBox* encoding_ = nullptr;
    QCheckBox* recursive_ = nullptr;
    QCheckBox* nested_ = nullptr;
    QCheckBox* caseSensitive_ = nullptr;
    QTreeWidget* results_ = nullptr;
    QTreeWidget* errors_ = nullptr;
    QTabWidget* tabs_ = nullptr;
    QLabel* status_ = nullptr;
    QProgressBar* progress_ = nullptr;
    QPushButton* start_ = nullptr;
    QPushButton* stop_ = nullptr;
    QPushButton* goTo_ = nullptr;
    QThread* worker_ = nullptr;
    bool closePending_ = false;
};
