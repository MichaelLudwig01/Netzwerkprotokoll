# include < iostream >
# include < b15f / b15f .h >
using namespace std ;
int main ()
{
    B15F & drv = B15F :: getInstance () ; //drv wird ein Objekt einer Klasse
    drv . setRegister (& DDRA , 0 x01 ) ; //Bit 7-1 Eingabe,Bit 0 Ausgabe
    while (1)
    {
        // Ausgabe
        cout << " Schreibe 0 " << endl ;
        drv . setRegister (& PORTA , 0) ; // ungeschicktes Alternieren
        cout << " Schreibe 1 " << endl ;
        drv . setRegister (& PORTA , 1) ;
    }
}