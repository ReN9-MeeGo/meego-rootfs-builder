// libndefhelper: only the URI record. Its public header (urindefrecord.h) declares getURI() alone.
#include <QByteArray>

class Q_DECL_EXPORT URINDEFRecord
{
public:
    URINDEFRecord(const QByteArray &id, const QByteArray &payload, const QByteArray &uri)
        : m_id(id), m_payload(payload), m_uri(uri) {}
    virtual ~URINDEFRecord();
    // The caller owns the result; 0 if the payload is not a URI.
    static URINDEFRecord *createFromData(const QByteArray &id, const QByteArray &payload);
    const QByteArray &getURI() const;

private:
    QByteArray m_id, m_payload, m_uri;
};

// NFC Forum, URI record type definition 1.0, table 3
static const char *const prefixes[] = {
    "", "http://www.", "https://www.", "http://", "https://", "tel:", "mailto:", "ftp://anonymous:anonymous@", "ftp://ftp.",
    "ftps://", "sftp://", "smb://", "nfs://", "ftp://", "dav://", "news:", "telnet://", "imap:", "rtsp://", "urn:", "pop:",
    "sip:", "sips:", "tftp:", "btspp://", "btl2cap://", "btgoep://", "tcpobex://", "irdaobex://", "file://", "urn:epc:id:",
    "urn:epc:tag:", "urn:epc:pat:", "urn:epc:raw:", "urn:epc:", "urn:nfc:"
};

URINDEFRecord::~URINDEFRecord()
{
}

URINDEFRecord *URINDEFRecord::createFromData(const QByteArray &id, const QByteArray &payload)
{
    if (payload.isEmpty())
        return 0;
    for (int i = 1; i < payload.size(); ++i)
        if (uchar(payload[i]) < 0x20)
            return 0;
    uchar code = payload[0];
    QByteArray uri = code < sizeof(prefixes) / sizeof(*prefixes) ? prefixes[code] : "";
    return new URINDEFRecord(id, payload, uri + payload.mid(1));
}

const QByteArray &URINDEFRecord::getURI() const
{
    return m_uri;
}
