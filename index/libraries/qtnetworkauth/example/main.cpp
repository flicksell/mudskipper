#include <QOAuth1Signature>
#include <QUrl>

int main() {
    QOAuth1Signature signature(QUrl("https://example.org/"));
    return !signature.hmacSha1().isEmpty() ? 0 : 1;
}
