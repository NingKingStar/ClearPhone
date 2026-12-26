#pragma once
#include <QDialog>
#include <memory>
class PcHost : public QDialog {
    Q_OBJECT
  public:
    PcHost();
    ~PcHost() override;
    Q_INVOKABLE void openPanel(QString preferred);
    void setAskBeforeConnect(bool ask);

  protected:
    bool nativeEvent(const QByteArray &, void *, qintptr *) override;
    void done(int result) override;

  private:
    struct State;
    std::unique_ptr<State> state;
};
