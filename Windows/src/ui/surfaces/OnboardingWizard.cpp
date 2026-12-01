#include "ui/surfaces/OnboardingWizard.h"

#include "app/FluxCopyApp.h"
#include "core/protocol/Flx1Client.h"
#include "ui/theme/SvgIcons.h"
#include "ui/theme/ThemeManager.h"
#include "ui/widgets/CustomControls.h"

#include <QCheckBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHostInfo>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QVBoxLayout>

namespace fluxcopy::ui {

OnboardingWizard::OnboardingWizard(app::FluxCopyApp* app, const device::DeviceEndpoint& endpoint, QWidget* parent)
    : FramelessWindow(app->theme(), false, parent), app_(app), endpoint_(endpoint) {
    setAttribute(Qt::WA_DeleteOnClose, true);
    setFixedWidth(640);
    setWindowTitleText(QStringLiteral("Asistente"), QStringLiteral("nuevo dispositivo"));

    const auto& pal = app_->theme()->palette();
    auto* body = new QWidget(this);
    auto* bLay = new QVBoxLayout(body);
    bLay->setContentsMargins(28, 22, 28, 20);
    bLay->setSpacing(14);

    auto* stepRow = new QHBoxLayout();
    stepRow->setSpacing(8);
    step1Lbl_ = new QLabel(QStringLiteral("1 Detectar"), body);
    step2Lbl_ = new QLabel(QStringLiteral("2 Instalar app"), body);
    step3Lbl_ = new QLabel(QStringLiteral("3 Emparejar"), body);
    stepRow->addWidget(step1Lbl_);
    stepRow->addWidget(step2Lbl_);
    stepRow->addWidget(step3Lbl_);
    stepRow->addStretch();
    bLay->addLayout(stepRow);

    auto* title = new QLabel(
        endpoint_.hasFluxCopyApp ? QStringLiteral("Empareja tu teléfono con FluxCopy")
                                 : QStringLiteral("Instala FluxCopy en tu teléfono"),
        body);
    title->setAlignment(Qt::AlignCenter);
    title->setStyleSheet(QStringLiteral("font-size: 17px; font-weight: 600;"));

    auto* desc = new QLabel(
        endpoint_.hasFluxCopyApp
            ? QStringLiteral("Introduce el PIN de 6 dígitos que aparece en la app FluxCopy del teléfono.")
            : QStringLiteral("Detectamos un Android sin la app FluxCopy. Elige un método de instalación para continuar."),
        body);
    desc->setWordWrap(true);
    desc->setAlignment(Qt::AlignCenter);
    desc->setObjectName(QStringLiteral("MutedText"));

    bLay->addWidget(title);
    bLay->addWidget(desc);

    auto* devCard = new QFrame(body);
    devCard->setObjectName(QStringLiteral("CardBox"));
    auto* dLay = new QHBoxLayout(devCard);
    dLay->setContentsMargins(14, 10, 14, 10);
    auto* dName = new QLabel(QStringLiteral("<b>%1</b><br><span style='font-size:11px;opacity:0.75'>%2</span>")
                                 .arg(endpoint_.displayName.toHtmlEscaped(),
                                      endpoint_.adbSerial.isEmpty() ? endpoint_.host : endpoint_.adbSerial),
                             devCard);
    auto* badge = new BadgeLabel(
        app_->theme(),
        endpoint_.hasFluxCopyApp ? BadgeLabel::Kind::Usb : BadgeLabel::Kind::Warn,
        endpoint_.hasFluxCopyApp ? QStringLiteral("App lista") : QStringLiteral("Sin app"),
        true,
        devCard);
    dLay->addWidget(dName, 1);
    dLay->addWidget(badge);
    bLay->addWidget(devCard);

    if (!endpoint_.hasFluxCopyApp) {
        auto* btnAuto = new QPushButton(QStringLiteral("Instalar automáticamente vía ADB (Recomendado)"), body);
        btnAuto->setObjectName(QStringLiteral("PrimaryBtn"));
        btnAuto->setMinimumHeight(40);
        btnAuto->setIcon(SvgIcons::icon(QStringLiteral("download"), QColor(pal.primaryBtnText), 16));
        connect(btnAuto, &QPushButton::clicked, this, &OnboardingWizard::onAutoInstallAdb);

        auto* btnManual = new QPushButton(QStringLiteral("Instalación manual (fallback Xiaomi / Oppo / vivo)"), body);
        btnManual->setMinimumHeight(38);
        btnManual->setIcon(SvgIcons::icon(QStringLiteral("doc"), QColor(pal.text2), 15));
        connect(btnManual, &QPushButton::clicked, this, &OnboardingWizard::onManualInstallFallback);

        bLay->addWidget(btnAuto);
        bLay->addWidget(btnManual);
    }

    auto* pinSection = new QFrame(body);
    pinSection->setStyleSheet(QStringLiteral("border-top: 1px solid %1; padding-top: 12px;").arg(pal.border1));
    auto* pLay = new QVBoxLayout(pinSection);
    pLay->setSpacing(12);

    auto* pinTitle = new QLabel(QStringLiteral("Emparejar por PIN (Wi-Fi / red local)"), pinSection);
    pinTitle->setAlignment(Qt::AlignCenter);
    pinTitle->setStyleSheet(QStringLiteral("font-size: 14px; font-weight: 600; border: none;"));
    pLay->addWidget(pinTitle);

    auto* boxesRow = new QHBoxLayout();
    boxesRow->setAlignment(Qt::AlignCenter);
    boxesRow->setSpacing(10);
    for (int i = 0; i < 6; ++i) {
        auto* box = new QLabel(pinSection);
        box->setFixedSize(44, 52);
        box->setAlignment(Qt::AlignCenter);
        pinBoxes_.append(box);
        boxesRow->addWidget(box);
    }
    pLay->addLayout(boxesRow);

    auto* padHost = new QWidget(pinSection);
    padHost->setFixedWidth(280);
    auto* padGrid = new QGridLayout(padHost);
    padGrid->setSpacing(6);
    const QStringList keys = {
        QStringLiteral("1"), QStringLiteral("2"), QStringLiteral("3"),
        QStringLiteral("4"), QStringLiteral("5"), QStringLiteral("6"),
        QStringLiteral("7"), QStringLiteral("8"), QStringLiteral("9"),
        QStringLiteral("Borrar"), QStringLiteral("0"), QStringLiteral("OK")
    };
    for (int i = 0; i < keys.size(); ++i) {
        auto* kb = new QPushButton(keys[i], padHost);
        kb->setMinimumHeight(38);
        kb->setStyleSheet(QStringLiteral("font-family: 'Cascadia Code', monospace; font-size: 14px; font-weight: 600;"));
        const QString k = keys[i];
        connect(kb, &QPushButton::clicked, this, [this, k]() {
            if (k == QLatin1String("Borrar")) popPinDigit();
            else if (k == QLatin1String("OK")) onPairAndOpen();
            else pushPinDigit(k);
        });
        padGrid->addWidget(kb, i / 3, i % 3);
    }
    pLay->addWidget(padHost, 0, Qt::AlignCenter);

    rememberCheck_ = new QCheckBox(QStringLiteral("Recordar este dispositivo"), pinSection);
    rememberCheck_->setChecked(true);
    pLay->addWidget(rememberCheck_, 0, Qt::AlignCenter);

    statusLbl_ = new QLabel(pinSection);
    statusLbl_->setAlignment(Qt::AlignCenter);
    statusLbl_->setObjectName(QStringLiteral("MutedText"));
    pLay->addWidget(statusLbl_);

    bLay->addWidget(pinSection);
    contentLayout()->addWidget(body);

    auto* foot = new QFrame(this);
    foot->setObjectName(QStringLiteral("FooterBar"));
    auto* fLay = new QHBoxLayout(foot);
    fLay->setContentsMargins(24, 12, 24, 12);
    auto* btnCancel = new QPushButton(QStringLiteral("Cancelar"), foot);
    btnCancel->setObjectName(QStringLiteral("GhostBtn"));
    connect(btnCancel, &QPushButton::clicked, this, &QWidget::close);

    auto* btnCheck = new QPushButton(QStringLiteral("Volver a comprobar"), foot);
    connect(btnCheck, &QPushButton::clicked, this, &OnboardingWizard::onRecheckDevice);

    pairBtn_ = new QPushButton(QStringLiteral("Emparejar y abrir explorador"), foot);
    pairBtn_->setObjectName(QStringLiteral("PrimaryBtn"));
    connect(pairBtn_, &QPushButton::clicked, this, &OnboardingWizard::onPairAndOpen);

    fLay->addWidget(btnCancel);
    fLay->addStretch();
    fLay->addWidget(btnCheck);
    fLay->addWidget(pairBtn_);
    contentLayout()->addWidget(foot);

    updateStepBadges(endpoint_.hasFluxCopyApp ? 3 : 2);
    updatePinBoxes();
}

void OnboardingWizard::updateStepBadges(int activeStep) {
    const auto& pal = app_->theme()->palette();
    auto styleStep = [&pal](QLabel* lbl, int step, int active) {
        const bool done = step < active;
        const bool curr = step == active;
        const QString col = done ? pal.mint : (curr ? pal.cyan : pal.text3);
        lbl->setStyleSheet(QStringLiteral(
            "background: %1; border: 1px solid %2; color: %3; border-radius: 6px;"
            "padding: 4px 10px; font-family: 'Cascadia Code', monospace; font-size: 10.5px; font-weight: 600;")
                               .arg(pal.bg3, curr ? pal.borderGlow : pal.border1, col));
    };
    styleStep(step1Lbl_, 1, activeStep);
    styleStep(step2Lbl_, 2, activeStep);
    styleStep(step3Lbl_, 3, activeStep);
}

void OnboardingWizard::pushPinDigit(const QString& d) {
    if (pinValue_.size() >= 6) return;
    pinValue_ += d;
    updatePinBoxes();
}

void OnboardingWizard::popPinDigit() {
    if (pinValue_.isEmpty()) return;
    pinValue_.chop(1);
    updatePinBoxes();
}

void OnboardingWizard::updatePinBoxes() {
    const auto& pal = app_->theme()->palette();
    for (int i = 0; i < pinBoxes_.size(); ++i) {
        const bool filled = i < pinValue_.size();
        const bool cursor = i == pinValue_.size();
        pinBoxes_[i]->setText(filled ? pinValue_.mid(i, 1) : QString());
        pinBoxes_[i]->setStyleSheet(QStringLiteral(
            "background: %1; border: 1px solid %2; border-radius: 9px;"
            "font-family: 'Cascadia Code', monospace; font-size: 22px; font-weight: 700; color: %3;")
                                        .arg(pal.bg3, cursor ? pal.cyan : (filled ? pal.borderGlow : pal.border2), pal.cyan));
    }
}

void OnboardingWizard::onAutoInstallAdb() {
    QString apkPath = app_->config()->apkBundlePath();
    if (!QFileInfo::exists(apkPath)) {
        apkPath = QFileDialog::getOpenFileName(
            this, QStringLiteral("Seleccionar APK de FluxCopy"), QString(), QStringLiteral("Android APK (*.apk)"));
        if (apkPath.isEmpty()) return;
        app_->config()->setApkBundlePath(apkPath);
    }

    statusLbl_->setText(QStringLiteral("Instalando FluxCopy vía ADB..."));
    const auto res = app_->deviceManager()->adb()->installApk(endpoint_.adbSerial, apkPath);
    if (res.ok) {
        statusLbl_->setText(QStringLiteral("¡APK instalado correctamente! Comprobando servicio..."));
        app_->deviceManager()->refreshNow();
        updateStepBadges(3);
    } else {
        QMessageBox::warning(
            this,
            QStringLiteral("Instalación ADB bloqueada"),
            QStringLiteral("El dispositivo rechazó la instalación automática:\n%1\n\nUsa 'Instalación manual (fallback)'.").arg(res.error));
    }
}

void OnboardingWizard::onManualInstallFallback() {
    QString apkPath = app_->config()->apkBundlePath();
    if (!QFileInfo::exists(apkPath)) {
        apkPath = QFileDialog::getOpenFileName(
            this, QStringLiteral("Seleccionar APK de FluxCopy"), QString(), QStringLiteral("Android APK (*.apk)"));
        if (apkPath.isEmpty()) return;
        app_->config()->setApkBundlePath(apkPath);
    }

    const QString fileName = QFileInfo(apkPath).fileName();
    const auto pushRes = app_->deviceManager()->adb()->pushFileToDownloads(endpoint_.adbSerial, apkPath, fileName);
    QString msg = pushRes.ok
        ? QStringLiteral("APK copiado a Descargas del teléfono (/sdcard/Download/%1).\n\n").arg(fileName)
        : QStringLiteral("Copia manualmente el archivo %1 al teléfono.\n\n").arg(fileName);
    msg += QStringLiteral(
        "Pasos en el teléfono:\n"
        "1. Abre el gestor de archivos → Descargas y toca %1.\n"
        "2. Permite 'Instalar apps de esta fuente' si el sistema lo solicita.\n"
        "3. Abre FluxCopy y concede 'Acceso a todos los archivos'.\n"
        "4. Pulsa 'Volver a comprobar' abajo.").arg(fileName);
    QMessageBox::information(this, QStringLiteral("Instalación manual FluxCopy"), msg);
}

void OnboardingWizard::onRecheckDevice() {
    app_->deviceManager()->refreshNow();
    device::DeviceEndpoint updated;
    if (app_->deviceManager()->findDevice(endpoint_.id, updated) && updated.hasFluxCopyApp) {
        endpoint_ = updated;
        statusLbl_->setText(QStringLiteral("FluxCopy detectado en el teléfono."));
        updateStepBadges(3);
    } else {
        statusLbl_->setText(QStringLiteral("Aún no se detecta cu.maxwell.fluxcopy en el teléfono."));
    }
}

void OnboardingWizard::onPairAndOpen() {
    if (rememberCheck_->isChecked() && !pinValue_.isEmpty()) {
        app_->deviceManager()->registerSavedPin(endpoint_.id, pinValue_);
    }

    QString err;
    if (!app_->deviceManager()->ensureEngineReady(endpoint_.id, true, err)) {
        statusLbl_->setText(err);
        return;
    }

    protocol::Flx1Client client;
    if (!client.connectAndHandshake(endpoint_.host, endpoint_.port, protocol::Role::Control,
                                    QHostInfo::localHostName(), pinValue_, 4000)) {
        statusLbl_->setText(client.lastError());
        return;
    }

    close();
    app_->openExplorerForDevice(endpoint_.id);
}

} // namespace fluxcopy::ui
