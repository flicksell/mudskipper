#include <mariadb/mysql.h>

int main() {
    MYSQL *client = mysql_init(nullptr);
    if (client == nullptr) return 1;
    my_bool verify = 0;
    int ok = mysql_options(client, MYSQL_OPT_SSL_VERIFY_SERVER_CERT, &verify);
    mysql_close(client);
    return ok;
}
