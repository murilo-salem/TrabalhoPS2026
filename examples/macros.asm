. Exemplo de definição e chamada aninhadas de macros.
INCR   MACRO &DEST,&VALOR=1
       LDA &DEST
       ADD #&VALOR
       STA &DEST
       MEND

SOMAR2 MACRO &DEST,&VALOR
       INCR &DEST,&VALOR
       INCR &DEST,&VALOR
       MEND

PROG   START 0
       LDA #1
       STA RESULT
       SOMAR2 RESULT,3
       RSUB
RESULT RESW 1
       END PROG
