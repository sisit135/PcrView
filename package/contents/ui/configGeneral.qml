import QtQuick
import QtQuick.Controls as QQC2
import org.kde.kirigami as Kirigami

Kirigami.FormLayout {
    id: form
    property alias cfg_selection: selection.text
    property string cfg_bank: "auto"
    property string cfg_backend: "auto"
    property alias cfg_valueLength: valueLength.value
    property string cfg_truncateMode: "prefix"
    property alias cfg_label: displayLabel.text
    property alias cfg_iconName: iconName.text
    property alias cfg_refreshSeconds: refreshSeconds.value
    property alias cfg_sysfsRoot: sysfsRoot.text
    property alias cfg_tcti: tcti.text
    property alias cfg_executable: executable.text
    QQC2.TextField {
        id: selection
        Kirigami.FormData.label: i18n("PCRs (0–23):")
        placeholderText: "0, 2, 7, 11"
    }
    QQC2.ComboBox {
        Kirigami.FormData.label: i18n("Bank:")
        model: ["auto", "sha256", "sha384", "sha512", "sha1"]
        currentIndex: Math.max(0, model.indexOf(form.cfg_bank))
        onActivated: function(index) { form.cfg_bank = model[index] }
    }
    QQC2.ComboBox {
        Kirigami.FormData.label: i18n("Backend:")
        textRole: "name"
        model: [
            {name: i18n("Automatic: sysfs, then TPM2-TSS"), value: "auto"},
            {name: i18n("Linux TPM sysfs"), value: "sysfs"},
            {name: i18n("TPM2-TSS public API"), value: "tss"},
            {name: i18n("systemd-analyze JSON"), value: "systemd"}
        ]
        currentIndex: Math.max(0, model.findIndex(entry => entry.value === form.cfg_backend))
        onActivated: function(index) { form.cfg_backend = model[index].value }
    }
    QQC2.SpinBox {
        id: valueLength
        Kirigami.FormData.label: i18n("Visible hex characters (0 = full):")
        from: 0; to: 128; editable: true
    }
    QQC2.ComboBox {
        Kirigami.FormData.label: i18n("Truncation:")
        textRole: "name"
        model: [
            {name: i18n("Keep beginning"), value: "prefix"},
            {name: i18n("Keep end"), value: "suffix"},
            {name: i18n("Keep beginning and end"), value: "middle"}
        ]
        currentIndex: Math.max(0, model.findIndex(entry => entry.value === form.cfg_truncateMode))
        onActivated: function(index) { form.cfg_truncateMode = model[index].value }
    }
    QQC2.TextField { id: displayLabel; Kirigami.FormData.label: i18n("Label before PCR number:") }
    QQC2.TextField {
        id: iconName
        Kirigami.FormData.label: i18n("Theme icon name:")
        placeholderText: "security-high"
    }
    QQC2.SpinBox {
        id: refreshSeconds
        Kirigami.FormData.label: i18n("Refresh seconds (0 = manual):")
        from: 0; to: 86400; stepSize: 5; editable: true
    }
    QQC2.TextField {
        id: sysfsRoot
        Kirigami.FormData.label: i18n("TPM sysfs directory:")
        placeholderText: "/sys/class/tpm/tpm0"
    }
    QQC2.TextField {
        id: tcti
        Kirigami.FormData.label: i18n("TPM2-TSS TCTI:")
        placeholderText: "device:/dev/tpmrm0"
    }
    QQC2.TextField {
        id: executable
        Kirigami.FormData.label: i18n("systemd-analyze executable:")
        placeholderText: "systemd-analyze"
    }
}
