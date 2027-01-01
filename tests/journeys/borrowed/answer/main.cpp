#define PY_SSIZE_T_CLEAN
#include <Python.h>

int main() {
  Py_Initialize();
  PyRun_SimpleString("print('python says', 6 * 7)");
  return Py_FinalizeEx() < 0 ? 1 : 0;
}
