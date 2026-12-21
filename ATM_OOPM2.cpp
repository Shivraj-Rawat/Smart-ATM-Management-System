/*
 * ============================================================
 *  SMART ATM MANAGEMENT SYSTEM  -  OOPM Case Study (C++98)
 *  IDE: Dev-C++ (Windows)      Interface: Console
 *
 *  Data files (must be in the same folder as the .exe):
 *     atm_data.csv          -> customer / admin / system database (must exist)
 *     atm_transactions.csv  -> transaction ledger (auto-created)
 *
 *  atm_data.csv record formats (one record per line):
 *     Customer :  ID,PIN,Name,Balance          e.g.  101,1234,Shiv,5000
 *     Admin    :  *ID,Password,Name            e.g.  *109,admin@109,Meera
 *     System   :  SYSTEM,ATM_FREEZED,*AdminID  e.g.  SYSTEM,ATM_FREEZED,*109
 *                 (present ONLY while the ATM is frozen)
 *  An optional header line such as  ID,PIN,Name,Balance  is skipped.
 *
 *  atm_transactions.csv holds two kinds of append-only records:
 *     Transaction :  CustomerID,Name,Type,Amount,Date,Time,BalanceAfter   (7 fields)
 *     System event:  SYSTEM,EventType,*AdminID,Date,Time                  (5 fields)
 *                    EventType is "ATM FREEZED" or "ATM UNFREEZED".
 *                    No passwords are ever stored in events.
 * ============================================================
 */

#include <iostream>  //cout, cin, endl
#include <fstream>   //   Reading and writing CSV files
#include <sstream>   //  Converting strings into numbers
#include <string>    //  C++ string
#include <iomanip>    // Formatting output using setw(), left, right
#include <ctime>     //  Getting current date and time
#include <cstdlib>   //  system() and exit()
#include <cstdio>    //  remove() and rename() for file operations
#include <exception>  // Standard exception class and what() function
#include <vector>     //  Holding the combined history rows
#include <algorithm>  //  stable_sort() for the chronological history

using namespace std;

// ------------------------------------------------------------
//  Global constants
// ------------------------------------------------------------
const char* CUSTOMER_FILE = "atm_data.csv";
const char* TEMP_FILE     = "atm_data.tmp";
const char* LEDGER_FILE   = "atm_transactions.csv";

const int  MAX_CUSTOMERS = 100;         // capacity of the customer array
const int  MAX_ADMINS    = 20;          // capacity of the admin array (admins do NOT count as customers)
const long MAX_AMOUNT    = 1000000L;    // limit for one transaction     //L suffix tells the compiler that this integer literal is of type long.
const long MAX_BALANCE   = 1000000000L; // upper limit for a balance

// ------------------------------------------------------------
//  EXCEPTION CLASSES  (Exception Handling)
// ------------------------------------------------------------
class ATMException : public exception    //Inherits from the standard exception class
{
protected:
    string message;                      //Stores the error message
public:
    ATMException(const string& msg) : message(msg) {}     //Constructor
    virtual ~ATMException() throw() {}                    //Virtual destructor
    virtual const char* what() const throw() { return message.c_str(); }   //Returns the error message
};

// Thrown for invalid amounts / insufficient balance
class TransactionException : public ATMException
{
public:
    TransactionException(const string& msg) : ATMException(msg) {}
};

// Thrown for problems while reading or writing the CSV files
class FileException : public ATMException
{
public:
    FileException(const string& msg) : ATMException(msg) {}
};

// Thrown when the admin enters invalid data (e.g. while adding a customer)
class ValidationException : public ATMException
{
public:
    ValidationException(const string& msg) : ATMException(msg) {}
};

// ------------------------------------------------------------
//  Small helper functions (String Handling)
// ------------------------------------------------------------

// Remove spaces, tabs, \r and \n from both ends of a string
string trim(const string& s)                                       //Removing unnecessary spaces
{
    const string whitespace = " \t\r\n";
    size_t start = s.find_first_not_of(whitespace);    //first character that is NOT whitespace.
    if (start == string::npos)
        return "";
    size_t end = s.find_last_not_of(whitespace);
    return s.substr(start, end - start + 1);
}

// Split one CSV line at commas. Returns the TOTAL number of fields
// found; only the first maxFields are stored in fields[].
int splitCSV(const string& line, string fields[], int maxFields)      //Separating CSV data because C++ reads the line as one string.
{
    int count = 0;
    string current = "";
    for (size_t i = 0; i <= line.size(); i++)
    {
        if (i == line.size() || line[i] == ',')
        {
            if (count < maxFields)
                fields[count] = trim(current);
            count++;
            current = "";
        }
        else
            current += line[i];
    }
    return count;
}

// Convert text to a whole number. Returns false if the text is not
// a complete valid number (e.g. "abc", "12.5", "").
bool parseLong(const string& text, long& value)                      //Converting string into a number  "5000"
{
    if (text.empty())
        return false;
    istringstream iss(text);
    iss >> value;
    if (iss.fail())
        return false;
    char extra;
    if (iss >> extra)          // leftover characters such as "12abc"
        return false;
    return true;
}

// Read a full line from the keyboard. Using getline() means bad input
// can never leave cin in a failed state (no infinite loops).
string readLine(const string& prompt)                               //Taking user input
{
    cout << prompt;
    string s;
    if (!getline(cin, s))                                  ///Instead of writing getline() repeatedly throughout the ATM program
    {
        cout << "\nInput closed. Exiting ATM." << endl;
        exit(0);               // all transactions (and the freeze state) are already saved
    }
    return trim(s);                                         /// to use it like readLine("Enter Customer ID: ");
}

void clearScreen()                                  ///Clearing the console
{
#ifdef _WIN32                         //Checks whether a macro is defined by Windows compilers
    system("cls");
#else
    system("clear");
#endif
}

// Overloaded helper functions (Compile-time polymorphism)
void printSeparator(char ch)                // Displaying a separator  prints a line containing 54 repetitions of a character.
{
    cout << string(54, ch) << endl;
}

void printSeparator(char ch, int width)     // same idea, but with a chosen width (used by the wide admin tables)
{
    cout << string(width, ch) << endl;
}

// Today's date as dd-mm-yyyy  (same format that the ledger stores)
string todayString()
{
    time_t now = time(0);
    struct tm* t = localtime(&now);
    char buf[32];
    strftime(buf, sizeof(buf), "%d-%m-%Y", t);
    return string(buf);
}

// Current date (dd-mm-yyyy) and time (HH:MM:SS) taken from ONE clock reading
void currentStamp(string& dateOut, string& timeOut)
{
    time_t now = time(0);
    struct tm* t = localtime(&now);
    char buf[32];
    strftime(buf, sizeof(buf), "%d-%m-%Y", t);
    dateOut = buf;
    strftime(buf, sizeof(buf), "%H:%M:%S", t);
    timeOut = buf;
}

// Turns "dd-mm-yyyy" + "HH:MM:SS" into the sortable text "yyyymmddHHMMSS".
// Comparing these keys as strings orders records by real date and time.
// A malformed date/time gives all zeros (such a record sorts first, not lost).
string makeSortKey(const string& d, const string& t)
{
    if (d.size() == 10 && d[2] == '-' && d[5] == '-' &&
        t.size() == 8  && t[2] == ':' && t[5] == ':')
    {
        string k = d.substr(6, 4) + d.substr(3, 2) + d.substr(0, 2)
                 + t.substr(0, 2) + t.substr(3, 2) + t.substr(6, 2);
        if (k.find_first_not_of("0123456789") == string::npos)
            return k;
    }
    return string(14, '0');
}

// Shorten text so it fits in a table column
string fit(const string& s, size_t width)
{
    if (s.size() <= width)
        return s;
    return s.substr(0, width);
}

// True if the text contains a comma (would corrupt the CSV file)
bool hasComma(const string& s)
{
    return s.find(',') != string::npos;
}

// ------------------------------------------------------------begin the actual OOPM implementation: classes, objects, encapsulation, 
//  CLASS: Person   (base class - Inheritance, Encapsulation)  inheritance, constructors, destructors and friend functions.
// ------------------------------------------------------------
class Person
{
private:                                                      //access specifiers
    string name;   //we don't want other parts of the program changing the name directly. This is encapsulation.                          **
public:
    Person() : name("") {}                                    //  default constructor.
    Person(const string& n) : name(n) {}                      //  parameterized constructor.
    virtual ~Person() {}                                      //  Destructor  virtual Because Customer inherits from Person

    string getName() const { return name; }
    void setName(const string& n) { name = n; }                //Getter and setter
};

// ------------------------------------------------------------
//  CLASS: Customer   (derived from Person)
//  ID, PIN and balance are PRIVATE. Access is through getters /
//  setters, a friend class (ATM) and a friend function.
// ------------------------------------------------------------
class Customer : public Person                             // Customer class — Derived class                    inheritance.             **
{
private:
    int    id;
    string pin;        // never displayed anywhere            Private data members
    long   balance;    // name is not declared again. It is inherited from Person.

public:
    Customer() : Person(""), id(0), pin(""), balance(0) {}                   // Default constructor:                                      *
    Customer(int custId, const string& custPin, const string& custName, long bal)           //Parameterized constructor:
        : Person(custName), id(custId), pin(custPin), balance(bal) {}                      //Destructor
    ~Customer() {}

    int  getId() const { return id; }
    long getBalance() const { return balance; }
    void setBalance(long newBalance) { balance = newBalance; }

    // Friend class: ATM may read the private PIN to authenticate and
    // to write the full customer record back to the CSV file.
    friend class ATM;                                                              //                          friend class ATM;         **

    // Friend function: prints a customer card using private data,
    // but deliberately never prints the PIN.
    friend void printCustomerCard(const Customer& c);                             // Friend function     defination
};

void printCustomerCard(const Customer& c)                                          //Friend function     declaration
{
    cout << left << setw(18) << "Customer Name"   << ": " << c.getName() << endl;
    cout << left << setw(18) << "Customer ID"     << ": " << c.id << endl;
    cout << left << setw(18) << "Account Balance" << ": Rs. " << c.balance << endl;
}

// ------------------------------------------------------------
//  CLASS: Admin   (derived from Person)
//  Admin ID (always starts with '*') and password are PRIVATE.
//  The password is only ever read by the friend class ATM and is
//  never displayed anywhere.
// ------------------------------------------------------------
class Admin : public Person                                // Inheritance: the admin name comes from Person
{
private:
    string adminId;      // e.g. "*109"  (includes the leading '*')
    string password;     // never displayed anywhere

public:
    Admin() : Person(""), adminId(""), password("") {}                                  // Default constructor
    Admin(const string& aid, const string& pwd, const string& adminName)                // Parameterized constructor
        : Person(adminName), adminId(aid), password(pwd) {}
    ~Admin() {}                                                                         // Destructor

    string getAdminId() const { return adminId; }

    // Friend class: ATM may read the private password to authenticate
    // and to write the admin record back to the CSV file.
    friend class ATM;
};

// ------------------------------------------------------------
//  CLASS: Transaction   (ABSTRACT base class - Abstraction)
//  Has pure virtual functions, so objects cannot be created
//  directly; only Deposit and Withdrawal can be created.
// ------------------------------------------------------------
class Transaction                                                                  //      Abstract class                                 **
{
private:
    static int sessionCount;                                                       // Static data member
                    //         static means this variable belongs to the class, not separately to every object.
protected:
    int    customerId;
    string customerName;
    long   amount;
    string dateStr;
    string timeStr;
    long   balanceAfter;

    // Fills in customer details, balance and the current date/time
    void stamp(const Customer& c)                                                     //copies customer details into the transaction record.
    {
        customerId   = c.getId();
        customerName = c.getName();
        balanceAfter = c.getBalance();

        time_t now = ::time(0);
        struct tm* t = localtime(&now);
        char buf[32];
        strftime(buf, sizeof(buf), "%d-%m-%Y", t);                                //strftime()   formats the date.
        dateStr = buf;
        strftime(buf, sizeof(buf), "%H:%M:%S", t);
        timeStr = buf;
    }

public:
    Transaction(long amt)                                                                //Constructor and destructor
        : customerId(0), customerName(""), amount(amt), dateStr(""),
          timeStr(""), balanceAfter(0) {}
    virtual ~Transaction() {}                                                      //Virtual destructor: important because this is a base class and derived objects may be handled through base-class pointers or references.

    // Pure virtual functions (Abstraction)                                                                               Abstraction     ** 
    virtual void   apply(Customer& c) = 0;
    virtual string getType() const = 0;

    // Virtual function, overridden in the derived classes
    virtual string getSuccessMessage() const = 0;

    long getAmount() const { return amount; }                        //Returns the transaction amount without modifying it.

    // One CSV ledger line. getType() is resolved at run time.
    string toCSV() const                                             //converting transaction data into a CSV row
    {
        ostringstream oss;
        oss << customerId << "," << customerName << "," << getType() << ","
            << amount << "," << dateStr << "," << timeStr << ","
            << balanceAfter;
        return oss.str();
    }

    // Static member functions
    static void markSuccessful() { sessionCount++; }
    static int  getSessionCount() { return sessionCount; }                   //returns the count.
};

int Transaction::sessionCount = 0;

// ------------------------------------------------------------
//  CLASS: Deposit   (derived from Transaction)                                                               //Inheritance and overriding   **
// ------------------------------------------------------------
class Deposit : public Transaction
{
public:
    Deposit(long amt) : Transaction(amt) {}

    // Function overriding
    virtual void apply(Customer& c)
    {
        if (amount <= 0)
            throw TransactionException("Deposit amount must be greater than zero.");
        if (amount > MAX_AMOUNT)
            throw TransactionException("Deposit exceeds the per-transaction limit of Rs. 1000000.");
        if (c.getBalance() + amount > MAX_BALANCE)
            throw TransactionException("This deposit would exceed the maximum allowed account balance.");

        c.setBalance(c.getBalance() + amount);
        stamp(c);
    }

    virtual string getType() const { return "Deposit"; }

    virtual string getSuccessMessage() const
    {
        ostringstream oss;
        oss << "Rs. " << amount << " deposited successfully.";
        return oss.str();
    }
};

// ------------------------------------------------------------
//  CLASS: Withdrawal   (derived from Transaction)
// ------------------------------------------------------------
class Withdrawal : public Transaction
{
public:
    Withdrawal(long amt) : Transaction(amt) {}

    virtual void apply(Customer& c)
    {
        if (amount <= 0)
            throw TransactionException("Withdrawal amount must be greater than zero.");
        if (amount > MAX_AMOUNT)
            throw TransactionException("Withdrawal exceeds the per-transaction limit of Rs. 1000000.");
        if (amount > c.getBalance())
            throw TransactionException("Insufficient balance. Withdrawal cancelled.");

        c.setBalance(c.getBalance() - amount);
        stamp(c);
    }

    virtual string getType() const { return "Withdrawal"; }

    virtual string getSuccessMessage() const
    {
        ostringstream oss;
        oss << "Rs. " << amount << " withdrawn successfully. Please collect your cash.";
        return oss.str();
    }
};

// ------------------------------------------------------------
//  One row of the admin's combined history (a transaction OR a
//  system event). Sorted by key = yyyymmddHHMMSS.
// ------------------------------------------------------------
struct HistoryRow
{
    string key;
    bool   isEvent;
    string id;        // customer ID, or admin ID for events
    string name;      // customer name (empty for events)
    string type;      // Deposit / Withdrawal / ATM FREEZED / ATM UNFREEZED
    string amount;
    string date;
    string time;
    string balance;
};

bool historyBefore(const HistoryRow& a, const HistoryRow& b)
{
    return a.key < b.key;
}

// ------------------------------------------------------------
//  CLASS: ATM   (friend of Customer and Admin; controls the whole program)
// ------------------------------------------------------------
class ATM
{
private:
    Customer* customers;     // dynamic array of customer records
    int       customerCount;
    Admin*    admins;        // dynamic array of admin records (NOT counted as customers)
    int       adminCount;
    Customer* current;       // customer logged in right now (or 0)
    Admin*    currentAdmin;  // admin logged in right now (or 0)
    bool      frozen;        // true while the ATM is frozen
    string    frozenBy;      // ID of the admin who froze the ATM, e.g. "*109"

    // Copying an ATM is not allowed (it owns dynamic arrays)
    ATM(const ATM&);
    ATM& operator=(const ATM&);

    // ---- data access / files ----
    Customer* findCustomer(int id);
    Admin*    findAdmin(const string& id);
    void saveCustomers();       // writes customers + admins + freeze record
    void appendTransaction(const Transaction& t);
    void appendLedgerLine(const string& line);                       // shared append-only writer
    void appendEvent(const string& eventType, const string& adminId); // freeze / unfreeze history

    // ---- screens ----
    void showWelcome();
    void loginScreen();
    void showMenu();
    void runSession();
    void frozenScreen();
    void showAdminMenu();
    void runAdminSession();

    // ---- customer operations ----
    void doBalance();
    void doDeposit();
    void doWithdraw();
    void doDetails();
    void doStatement();
    void performTransaction(Transaction& t);

    // ---- admin operations ----
    void showHistory(bool todayOnly);   // transactions + ATM events, oldest first
    void doTodayTransactions();
    void doAllCustomers();
    void doAddCustomer();
    void doAllTransactions();   // transactions + system events, oldest first
    void doAllAdmins();
    bool doFreeze();            // returns true if the ATM was frozen

    // Overloaded functions (Compile-time polymorphism)
    void displayBalance(const Customer& c);
    void displayBalance(const Customer& c, long oldBalance);

public:
    ATM() : customers(new Customer[MAX_CUSTOMERS]), customerCount(0),
            admins(new Admin[MAX_ADMINS]), adminCount(0),
            current(0), currentAdmin(0), frozen(false), frozenBy("") {}
    ~ATM() { delete[] customers; delete[] admins; }

    void loadCustomers();   // throws FileException
    void run();             // runs forever
};

// ---------------- file handling ----------------

void ATM::loadCustomers()
{
    ifstream in(CUSTOMER_FILE);
    if (!in)
        throw FileException(
            "The customer database 'atm_data.csv' was not found.\n"
            "  Create it in the same folder as this program (see instructions).");

    customerCount = 0;
    adminCount    = 0;
    frozen        = false;
    frozenBy      = "";

    string line;
    int lineNo = 0;
    bool firstRecord = true;

    while (getline(in, line))
    {
        lineNo++;
        string text = trim(line);
        if (text.empty())
            continue;

        string f[8];
        int n = splitCSV(text, f, 8);

        ostringstream where;
        where << "Line " << lineNo << " of atm_data.csv is invalid. ";

        bool wasFirst = firstRecord;
        firstRecord = false;

        // ---------- SYSTEM record:  SYSTEM,ATM_FREEZED,*AdminID ----------
        if (f[0] == "SYSTEM")
        {
            if (n != 3 || f[1] != "ATM_FREEZED")
                throw FileException(where.str() + "Expected: SYSTEM,ATM_FREEZED,*AdminID");
            if (f[2].empty() || f[2][0] != '*')
                throw FileException(where.str() + "The freezing admin ID must start with '*'.");
            if (frozen)
                throw FileException(where.str() + "Duplicate freeze record.");
            frozen   = true;
            frozenBy = f[2];
        }
        // ---------- ADMIN record:  *ID,Password,Name ----------
        else if (!f[0].empty() && f[0][0] == '*')
        {
            if (n != 2 && n != 3)
                throw FileException(where.str() + "Expected: *ID,Password,Name");

            string digits = f[0].substr(1);
            long aidNum = 0;
            if (!parseLong(digits, aidNum) || aidNum <= 0 || digits.size() > 9
                || digits.find_first_not_of("0123456789") != string::npos)
                throw FileException(where.str() + "Admin ID must be '*' followed by a positive number.");
            if (f[1].empty())
                throw FileException(where.str() + "Admin password is empty.");
            if (findAdmin(f[0]) != 0)
                throw FileException(where.str() + "Duplicate Admin ID.");
            if (adminCount >= MAX_ADMINS)
                throw FileException("The database has more than 20 admins. "
                                    "Increase MAX_ADMINS in the source code.");

            string aname = (n == 3) ? f[2] : string("");
            admins[adminCount] = Admin(f[0], f[1], aname);
            adminCount++;
        }
        // ---------- CUSTOMER record:  ID,PIN,Name,Balance ----------
        else
        {
            if (n != 4)
                throw FileException(where.str() + "Expected: ID,PIN,Name,Balance");

            long id = 0, bal = 0;
            bool idOk = parseLong(f[0], id);

            // An optional header line (first non-empty line, non-numeric ID) is skipped
            if (wasFirst && !idOk)
                continue;

            if (!idOk || id <= 0 || id > 999999999L)
                throw FileException(where.str() + "Customer ID must be a positive number.");
            if (f[1].empty())
                throw FileException(where.str() + "PIN is empty.");
            if (f[2].empty())
                throw FileException(where.str() + "Customer name is empty.");
            if (!parseLong(f[3], bal) || bal < 0 || bal > MAX_BALANCE)
                throw FileException(where.str() + "Balance must be a whole number, zero or more.");
            if (findCustomer((int)id) != 0)
                throw FileException(where.str() + "Duplicate Customer ID.");
            if (customerCount >= MAX_CUSTOMERS)
                throw FileException("The database has more than 100 customers. "
                                    "Increase MAX_CUSTOMERS in the source code.");

            customers[customerCount] = Customer((int)id, f[1], f[2], bal);
            customerCount++;
        }
    }
    in.close();

    if (customerCount == 0 && adminCount == 0)
        throw FileException(
            "The customer database 'atm_data.csv' is empty.\n"
            "  Add at least one customer line, e.g.  101,1234,Shiv,5000\n"
            "  and/or an admin line, e.g.  *109,admin123,Meera");

    // A freeze record must point to a real admin, otherwise nobody could unfreeze.
    if (frozen && findAdmin(frozenBy) == 0)
        throw FileException(
            "The ATM is marked as frozen by '" + frozenBy + "', but that admin "
            "does not exist in atm_data.csv.\n"
            "  Add the admin record or remove the SYSTEM line.");
}

// Writes ALL records (customers, admins, freeze record) to a temporary
// file first, then replaces the real file. If anything fails, the
// original file stays untouched.
void ATM::saveCustomers()
{
    ofstream out(TEMP_FILE);
    if (!out)
        throw FileException("Could not create the temporary data file. Changes not saved.");

    for (int i = 0; i < customerCount; i++)
        out << customers[i].id << "," << customers[i].pin << ","
            << customers[i].getName() << "," << customers[i].balance << "\n";

    for (int i = 0; i < adminCount; i++)
        out << admins[i].adminId << "," << admins[i].password << ","
            << admins[i].getName() << "\n";

    if (frozen)
        out << "SYSTEM,ATM_FREEZED," << frozenBy << "\n";

    out.flush();
    if (!out)
    {
        out.close();
        remove(TEMP_FILE);
        throw FileException("Error while writing customer data. Changes not saved.");
    }
    out.close();

    if (remove(CUSTOMER_FILE) != 0)
    {
        remove(TEMP_FILE);
        throw FileException("Could not update atm_data.csv (is it open in another program?).");
    }
    if (rename(TEMP_FILE, CUSTOMER_FILE) != 0)
        throw FileException("Could not finish saving. Your latest data is in atm_data.tmp - "
                            "rename it to atm_data.csv.");
}

// Appends one line to the ledger (old records are never deleted).
// Writes the header first if the ledger is missing or empty.
void ATM::appendLedgerLine(const string& line)
{
    bool needHeader;
    {
        ifstream probe(LEDGER_FILE);
        needHeader = (!probe) || (probe.peek() == EOF);
    }

    ofstream out(LEDGER_FILE, ios::app);
    if (!out)
        throw FileException("Could not open atm_transactions.csv for writing.");

    if (needHeader)
        out << "CustomerID,Name,Type,Amount,Date,Time,BalanceAfter\n";
    out << line << "\n";
    out.flush();
    if (!out)
        throw FileException("Could not write to atm_transactions.csv.");
}

void ATM::appendTransaction(const Transaction& t)
{
    appendLedgerLine(t.toCSV());
}

// Records one ATM freeze/unfreeze event:  SYSTEM,EventType,*AdminID,Date,Time
// It has 5 fields, so customer/transaction readers (which need 7) ignore it.
void ATM::appendEvent(const string& eventType, const string& adminId)
{
    string d, t;
    currentStamp(d, t);
    appendLedgerLine("SYSTEM," + eventType + "," + adminId + "," + d + "," + t);
}

Customer* ATM::findCustomer(int id)
{
    for (int i = 0; i < customerCount; i++)
        if (customers[i].id == id)
            return &customers[i];
    return 0;
}

Admin* ATM::findAdmin(const string& id)
{
    for (int i = 0; i < adminCount; i++)
        if (admins[i].adminId == id)
            return &admins[i];
    return 0;
}

// ---------------- screens ----------------

void ATM::showWelcome()
{
    printSeparator('=');
    cout << "              SMART ATM MANAGEMENT SYSTEM" << endl;
    printSeparator('=');
    cout << "              Welcome! Please log in." << endl;
    cout << "   Successful transactions this run : "
         << Transaction::getSessionCount() << endl;
    printSeparator('-');
    cout << endl;
}

void ATM::loginScreen()
{
    current = 0;
    currentAdmin = 0;
    clearScreen();
    showWelcome();

    while (true)
    {
        string idText = readLine("Enter Customer ID : ");
        string pin    = readLine("Enter PIN         : ");

        // IDs starting with '*' are admin accounts
        if (!idText.empty() && idText[0] == '*')
        {
            Admin* a = findAdmin(idText);
            if (a != 0 && a->password == pin)
            {
                currentAdmin = a;
                return;
            }
            cout << "\n[ERROR] Invalid Admin ID or password. Please try again.\n" << endl;
            continue;
        }

        long id = 0;
        Customer* c = 0;
        if (parseLong(idText, id) && id > 0 && id <= 999999999L)
            c = findCustomer((int)id);

        if (c != 0 && c->pin == pin)
        {
            current = c;
            return;
        }
        cout << "\n[ERROR] Invalid Customer ID or PIN. Please try again.\n" << endl;
    }
}

// Shown whenever the ATM is frozen (also right after a restart).
// Only the password of the admin who froze the ATM unlocks it.
void ATM::frozenScreen()
{
    string msg = "";

    while (frozen)
    {
        // The screen is redrawn on every attempt, so messages never pile up.
        clearScreen();
        printSeparator('=');
        cout << "                       ATM FROZEN" << endl;
        printSeparator('=');
        cout << "  This ATM is temporarily out of service." << endl;
        cout << "  Frozen by admin : " << frozenBy << endl;
        cout << "  Enter that admin's passkey to unlock the ATM." << endl;
        printSeparator('-');
        if (!msg.empty())
            cout << msg << endl;
        cout << endl;

        string pass = readLine("Enter admin passkey: ");

        Admin* a = findAdmin(frozenBy);
        if (a != 0 && a->password == pass)
        {
            frozen = false;                 // remove the freeze record...
            try
            {
                saveCustomers();            // ...write the file without it...
                appendEvent("ATM UNFREEZED", frozenBy);   // ...and log the event
            }
            catch (FileException& e)
            {
                frozen = true;              // could not save/log: stay frozen
                try { saveCustomers(); } catch (FileException&) {}
                msg = string("[ERROR] ") + e.what() + "\nThe ATM remains frozen. Please try again.";
                continue;
            }
            frozenBy = "";
            clearScreen();
            return;                         // run() now shows the normal login page
        }
        msg = "Wrong passkey entered!";
    }
}

void ATM::showMenu()
{
    cout << endl;
    printSeparator('-');
    cout << "  1. Balance Enquiry     4. Customer Details" << endl;
    cout << "  2. Cash Deposit        5. Mini Statement" << endl;
    cout << "  3. Cash Withdrawal     6. Logout" << endl;
    printSeparator('-');
}

void ATM::runSession()
{
    clearScreen();
    printSeparator('=');
    cout << "                    ATM DASHBOARD" << endl;
    printSeparator('=');
    cout << "Welcome, " << current->getName() << "!" << endl << endl;
    printCustomerCard(*current);

    bool active = true;
    while (active)
    {
        showMenu();
        string input = readLine("Enter your choice (1-6): ");
        long choice = 0;
        if (!parseLong(input, choice))
            choice = -1;
        cout << endl;

        switch (choice)
        {
            case 1: doBalance();   break;
            case 2: doDeposit();   break;
            case 3: doWithdraw();  break;
            case 4: doDetails();   break;
            case 5: doStatement(); break;
            case 6: active = false; break;
            default:
                cout << "[ERROR] Invalid choice. Please enter a number from 1 to 6." << endl;
        }
    }

    // Logout: make sure the latest balances are saved, then return
    // to the login screen (run() calls loginScreen() which clears the screen).
    try
    {
        saveCustomers();
    }
    catch (FileException& e)
    {
        cout << "[WARNING] " << e.what() << endl;
        cout << "Please inform the bank. Press Enter to continue.";
        string dummy;
        getline(cin, dummy);
    }
    current = 0;
}

// ---------------- admin screens ----------------

void ATM::showAdminMenu()
{
    cout << endl;
    printSeparator('-');
    cout << "                 ADMIN DASHBOARD" << endl;
    printSeparator('-');
    cout << endl;
    cout << "  1. View Today's Transactions" << endl;
    cout << "  2. View All Transactions" << endl;
    cout << "  3. View All Customers" << endl;
    cout << "  4. View All Admins" << endl;
    cout << "  5. Add New Customer" << endl;
    cout << "  6. Logout" << endl;
    cout << endl;
    cout << "  7. Freeze ATM" << endl;
    cout << endl;
    printSeparator('-');
}

void ATM::runAdminSession()
{
    clearScreen();
    string who = currentAdmin->getName();
    if (who.empty())
        who = currentAdmin->getAdminId();
    cout << "Welcome, " << who << "!  (" << currentAdmin->getAdminId() << ")" << endl;

    bool active = true;
    while (active)
    {
        showAdminMenu();
        string input = readLine("Enter your choice (1-7): ");
        long choice = 0;
        if (!parseLong(input, choice))
            choice = -1;
        cout << endl;

        switch (choice)
        {
            case 1: doTodayTransactions(); break;
            case 2: doAllTransactions();   break;
            case 3: doAllCustomers();      break;
            case 4: doAllAdmins();         break;
            case 5: doAddCustomer();       break;
            case 6: active = false;        break;      // Logout
            case 7:
                if (doFreeze())
                    active = false;        // ATM is frozen: leave the dashboard
                break;
            default:
                cout << "[ERROR] Invalid choice. Please enter a number from 1 to 7." << endl;
        }
    }
    currentAdmin = 0;
}

// ---------------- customer operations ----------------

void ATM::displayBalance(const Customer& c)
{
    cout << "Current Balance : Rs. " << c.getBalance() << endl;
}

void ATM::displayBalance(const Customer& c, long oldBalance)
{
    cout << "Previous Balance: Rs. " << oldBalance << endl;
    cout << "Updated Balance : Rs. " << c.getBalance() << endl;
}

void ATM::doBalance()
{
    printSeparator('-');
    cout << "BALANCE ENQUIRY" << endl;
    printSeparator('-');
    displayBalance(*current);
}

void ATM::doDeposit()
{
    printSeparator('-');
    cout << "CASH DEPOSIT" << endl;
    printSeparator('-');

    long amt = 0;
    if (!parseLong(readLine("Enter deposit amount (Rs.): "), amt))
    {
        cout << "[ERROR] Invalid input. Please enter a whole number." << endl;
        return;
    }
    Deposit d(amt);
    performTransaction(d);
}

void ATM::doWithdraw()
{
    printSeparator('-');
    cout << "CASH WITHDRAWAL" << endl;
    printSeparator('-');

    long amt = 0;
    if (!parseLong(readLine("Enter withdrawal amount (Rs.): "), amt))
    {
        cout << "[ERROR] Invalid input. Please enter a whole number." << endl;
        return;
    }
    Withdrawal w(amt);
    performTransaction(w);
}

// Takes a Transaction REFERENCE, so t.apply() and t.getType() call the
// Deposit or Withdrawal version at run time (Runtime Polymorphism).
void ATM::performTransaction(Transaction& t)
{
    long oldBalance = current->getBalance();

    try
    {
        t.apply(*current);            // virtual call - may throw TransactionException

        try
        {
            saveCustomers();          // 1. update atm_data.csv
            appendTransaction(t);     // 2. add to atm_transactions.csv
        }
        catch (FileException&)
        {
            // Undo the change so memory and files stay consistent
            current->setBalance(oldBalance);
            try { saveCustomers(); } catch (FileException&) {}
            throw;
        }

        Transaction::markSuccessful();
        cout << "[SUCCESS] " << t.getSuccessMessage() << endl;
        displayBalance(*current, oldBalance);
    }
    catch (TransactionException& e)
    {
        cout << "[ERROR] " << e.what() << endl;
    }
    catch (FileException& e)
    {
        cout << "[ERROR] " << e.what() << endl;
        cout << "The transaction was cancelled and your balance is unchanged." << endl;
    }
}

void ATM::doDetails()
{
    printSeparator('-');
    cout << "CUSTOMER DETAILS" << endl;
    printSeparator('-');
    printCustomerCard(*current);
}

void ATM::doStatement()
{
    printSeparator('-');
    cout << "MINI STATEMENT / TRANSACTION HISTORY" << endl;
    printSeparator('-');

    int found = 0;
    ifstream in(LEDGER_FILE);

    if (in)
    {
        string line;
        while (getline(in, line))
        {
            string text = trim(line);
            if (text.empty())
                continue;

            string f[10];
            if (splitCSV(text, f, 10) != 7)
                continue;

            long id = 0;
            if (!parseLong(f[0], id))      // skips the header line
                continue;
            if (id != current->getId())    // only this customer's records
                continue;

            if (found == 0)
            {
                cout << left
                     << setw(5)  << "No."
                     << setw(12) << "Date"
                     << setw(10) << "Time"
                     << setw(12) << "Type"
                     << right
                     << setw(10) << "Amount"
                     << setw(12) << "Balance" << endl;
                printSeparator('-');
            }
            found++;
            cout << left
                 << setw(5)  << found
                 << setw(12) << f[4]
                 << setw(10) << f[5]
                 << setw(12) << f[2]
                 << right
                 << setw(10) << f[3]
                 << setw(12) << f[6] << endl;
        }
    }

    if (found == 0)
        cout << "No transactions found for this account." << endl;
    else
    {
        printSeparator('-');
        cout << "Total transactions: " << found << endl;
    }
}

// ---------------- admin operations ----------------

// Reads atm_transactions.csv and shows customer transactions AND ATM
// freeze/unfreeze events together, sorted oldest to newest. If todayOnly is
// true, only records dated today are shown.
void ATM::showHistory(bool todayOnly)
{
    string today = todayString();

    vector<HistoryRow> rows;
    ifstream in(LEDGER_FILE);          // a missing ledger simply gives zero records
    if (in)
    {
        string line;
        while (getline(in, line))
        {
            string text = trim(line);
            if (text.empty())
                continue;

            string f[10];
            int n = splitCSV(text, f, 10);
            HistoryRow r;

            if (n == 7)                                   // transaction record
            {
                long id = 0;
                if (!parseLong(f[0], id))                 // skips the header line
                    continue;
                r.isEvent = false;
                r.id = f[0];  r.name = f[1];  r.type = f[2];  r.amount = f[3];
                r.date = f[4]; r.time = f[5]; r.balance = f[6];
            }
            else if (n == 5 && f[0] == "SYSTEM")          // freeze / unfreeze event
            {
                if ((f[1] != "ATM FREEZED" && f[1] != "ATM UNFREEZED")
                    || f[2].empty() || f[2][0] != '*')
                    continue;
                r.isEvent = true;
                r.id = f[2];  r.name = "";  r.type = f[1];  r.amount = "";
                r.date = f[3]; r.time = f[4]; r.balance = "";
            }
            else
                continue;

            if (todayOnly && r.date != today)             // keep only today's records
                continue;

            r.key = makeSortKey(r.date, r.time);
            rows.push_back(r);
        }
    }

    if (rows.empty())
    {
        if (todayOnly)
            cout << "No transactions or ATM events have been recorded today (" << today << ")." << endl;
        else
            cout << "No transactions or ATM events have been recorded yet." << endl;
        return;
    }

    // stable_sort keeps file order for records with an identical timestamp
    stable_sort(rows.begin(), rows.end(), historyBefore);

    const int W = 79;
    cout << left
         << setw(4)  << "No."
         << setw(11) << "Date"
         << setw(9)  << "Time"
         << setw(14) << "Type / Event"
         << setw(10) << "ID"
         << setw(11) << "Name"
         << right
         << setw(9)  << "Amount"
         << setw(11) << "Balance" << endl;
    printSeparator('-', W);

    int txCount = 0, evCount = 0;
    for (size_t i = 0; i < rows.size(); i++)
    {
        const HistoryRow& r = rows[i];
        if (r.isEvent) evCount++; else txCount++;
        cout << left
             << setw(4)  << (int)(i + 1)
             << setw(11) << r.date
             << setw(9)  << r.time
             << setw(14) << r.type
             << setw(10) << r.id
             << setw(11) << (r.isEvent ? string("-") : fit(r.name, 10))
             << right
             << setw(9)  << (r.isEvent ? string("-") : r.amount)
             << setw(11) << (r.isEvent ? string("-") : r.balance) << endl;
    }
    printSeparator('-', W);
    cout << "Total: " << rows.size() << " records  (" << txCount
         << " transactions, " << evCount << " ATM events)" << endl;
    cout << "For ATM events the ID column is the admin ID." << endl;
}

void ATM::doTodayTransactions()
{
    printSeparator('-');
    cout << "TODAY'S TRANSACTIONS & ATM EVENTS  (" << todayString() << ")" << endl;
    printSeparator('-');
    showHistory(true);
}

void ATM::doAllTransactions()
{
    printSeparator('-');
    cout << "ALL TRANSACTIONS & ATM EVENTS  (oldest first)" << endl;
    printSeparator('-');
    showHistory(false);
}

void ATM::doAllCustomers()
{
    printSeparator('-');
    cout << "ALL CUSTOMERS" << endl;
    printSeparator('-');

    if (customerCount == 0)
    {
        cout << "No customers are registered." << endl;
        return;
    }

    cout << left
         << setw(6)  << "No."
         << setw(14) << "Customer ID"
         << setw(26) << "Name"
         << right
         << setw(16) << "Balance (Rs.)" << endl;
    printSeparator('-', 62);
    for (int i = 0; i < customerCount; i++)       // PIN is deliberately never printed
    {
        cout << left
             << setw(6)  << (i + 1)
             << setw(14) << customers[i].getId()
             << setw(26) << fit(customers[i].getName(), 24)
             << right
             << setw(16) << customers[i].getBalance() << endl;
    }
    printSeparator('-', 62);
    cout << "Total customers: " << customerCount << endl;
}

void ATM::doAddCustomer()
{
    printSeparator('-');
    cout << "ADD NEW CUSTOMER" << endl;
    printSeparator('-');

    try
    {
        if (customerCount >= MAX_CUSTOMERS)
            throw ValidationException("Customer limit of 100 reached. Cannot add more customers.");

        string idText = readLine("Enter new Customer ID        : ");
        if (idText.empty())
            throw ValidationException("Customer ID cannot be empty.");
        if (idText[0] == '*')
            throw ValidationException("Customer ID must not start with '*' (reserved for admins).");

        long id = 0;
        if (!parseLong(idText, id) || id <= 0 || id > 999999999L)
            throw ValidationException("Customer ID must be a positive whole number (max 9 digits).");
        if (findCustomer((int)id) != 0)
            throw ValidationException("This Customer ID already exists.");

        string name = readLine("Enter customer name          : ");
        if (name.empty())
            throw ValidationException("Customer name cannot be empty.");
        if (hasComma(name))
            throw ValidationException("Customer name must not contain a comma.");

        string pin = readLine("Enter customer PIN           : ");
        if (pin.empty())
            throw ValidationException("PIN cannot be empty.");
        if (hasComma(pin))
            throw ValidationException("PIN must not contain a comma.");

        long bal = 0;
        if (!parseLong(readLine("Enter initial balance (Rs.)  : "), bal)
            || bal < 0 || bal > MAX_BALANCE)
            throw ValidationException("Balance must be a whole number between 0 and 1000000000.");

        customers[customerCount] = Customer((int)id, pin, name, bal);
        customerCount++;

        try
        {
            saveCustomers();
        }
        catch (FileException&)
        {
            customerCount--;              // undo: keep memory and file consistent
            throw;
        }

        cout << endl << "[SUCCESS] Customer '" << name << "' (ID " << id
             << ") added with balance Rs. " << bal << "." << endl;
    }
    catch (ValidationException& e)
    {
        cout << "[ERROR] " << e.what() << endl;
        cout << "Customer was not added." << endl;
    }
    catch (FileException& e)
    {
        cout << "[ERROR] " << e.what() << endl;
        cout << "Customer was not added." << endl;
    }
}

void ATM::doAllAdmins()
{
    printSeparator('-');
    cout << "ALL ADMINS" << endl;
    printSeparator('-');

    if (adminCount == 0)
    {
        cout << "No admins are registered." << endl;
        return;
    }

    cout << left
         << setw(6)  << "No."
         << setw(14) << "Admin ID"
         << setw(26) << "Name" << endl;
    printSeparator('-', 46);
    for (int i = 0; i < adminCount; i++)          // password is deliberately never printed
    {
        string nm = admins[i].getName();
        if (nm.empty())
            nm = "(not available)";
        cout << left
             << setw(6)  << (i + 1)
             << setw(14) << admins[i].getAdminId()
             << setw(26) << fit(nm, 24) << endl;
    }
    printSeparator('-', 46);
    cout << "Total admins: " << adminCount << endl;
}

// Freezes the whole ATM. The freeze is written to atm_data.csv as
//     SYSTEM,ATM_FREEZED,*AdminID
// so it survives program termination and restart. The password is NOT
// stored here; it is verified against the admin's own account record.
bool ATM::doFreeze()
{
    printSeparator('-');
    cout << "FREEZE ATM" << endl;
    printSeparator('-');
    cout << "Freezing blocks ALL customer and admin access until you enter" << endl;
    cout << "your admin passkey on the ATM FROZEN screen." << endl << endl;

    string ans = readLine("Are you sure you want to freeze the ATM? (Y/N): ");
    if (ans != "Y" && ans != "y")
    {
        cout << "Freeze cancelled. The ATM remains active." << endl;
        return false;
    }

    frozen   = true;
    frozenBy = currentAdmin->getAdminId();
    try
    {
        saveCustomers();                              // 1. freeze record in atm_data.csv
        appendEvent("ATM FREEZED", frozenBy);         // 2. permanent history event
    }
    catch (FileException& e)
    {
        frozen   = false;                 // not saved/logged, so do not freeze
        frozenBy = "";
        try { saveCustomers(); } catch (FileException&) {}
        cout << "[ERROR] " << e.what() << endl;
        cout << "The ATM was NOT frozen." << endl;
        return false;
    }

    cout << "[SUCCESS] The ATM is now FROZEN." << endl;
    cout << "Press Enter to continue...";
    string dummy;
    getline(cin, dummy);
    return true;
}

// ---------------- main loop ----------------

void ATM::run()
{
    while (true)          // Logout only ends a session, not the program
    {
        if (frozen)
        {
            frozenScreen();       // blocks until the correct passkey is entered
            continue;             // then show the normal login page
        }

        loginScreen();
        if (currentAdmin != 0)
            runAdminSession();
        else
            runSession();
    }
}

// ------------------------------------------------------------
//  main
// ------------------------------------------------------------
int main()
{
    ATM atm;

    try
    {
        atm.loadCustomers();
    }
    catch (FileException& e)
    {
        cout << "=== ATM CANNOT START ===" << endl;
        cout << "  " << e.what() << endl;
        cout << "\nNo customers are created automatically." << endl;
        cout << "Press Enter to exit...";
        string dummy;
        getline(cin, dummy);
        return 1;
    }

    atm.run();
    return 0;
}
