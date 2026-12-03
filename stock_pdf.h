#ifndef SHEETFIT_STOCK_PDF_H
#define SHEETFIT_STOCK_PDF_H
#include <stdio.h>
typedef struct { char cell[5][100]; } StockPdfRow;
int write_stock_pdf(FILE *,const StockPdfRow *,int,const StockPdfRow *,int);
#endif
