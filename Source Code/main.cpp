#include <iostream>

#include "Others/InterfaceSelector.h"
#include "Move/AttackTables.h"

int main(int argc, char* argv[])
{
    std::ios::sync_with_stdio(false);
    std::cin.tie(nullptr);

    AttackTables::initAttackTables();

    return InterfaceSelector::run(argc, argv);
}