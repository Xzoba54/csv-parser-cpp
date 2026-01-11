#include "../CSVparser.hpp"
#include <iostream>

int main(){
    CSV::CSVReader csv("data.csv");

    CSV::CSVRow row = csv.getRow(2);

    std::cout << '[' << row[0] << "] [" << row[1] << "] [" << row[2] << ']';
}