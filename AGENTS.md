See [CLAUDE.md](CLAUDE.md) at the repo root for project facts, build instructions and documentation locations.

# Zasady pracy nad forkiem OGSR Engine

## Komunikacja i ciągłość prac

- Pisz po polsku, również w raportach, planach i dokumentacji. Zachowuj oryginalne nazwy klas, funkcji, plików i parametrów. W kodzie stosuj konwencje danego modułu.
- Na początku sesji przeczytaj aktualny stan prac w docs/migracja/, jeśli istnieje. Porównaj go z bieżącym kodem i historią Git. Zgłaszaj rozbieżności.
- Wyjaśniaj decyzje techniczne przez ich konsekwencje dla projektu. Przy istotnym wyborze opisz koszt, ryzyko i sposób sprawdzenia rozwiązania.

## Repozytorium i materiały zewnętrzne

- Sprawdź katalog główny repozytorium, gałąź, identyfikator HEAD i lokalne zmiany. Pracuj na osobnej gałęzi przeznaczonej do zadania. Nie modyfikuj gałęzi bazowej.
- Zachowaj zmiany obu współautorów. Nie cofaj ich, nie odkładaj do schowka Git i nie nadpisuj. Jeśli kolidują z zadaniem, wskaż konkretne pliki i kontynuuj niezależne prace.
- Instalację GAMMA Romeo, profil menedżera modów i nagrania traktuj jako materiały tylko do odczytu. Nie kieruj wyników kompilacji do katalogu działającej gry.
- Nie umieszczaj w Git zewnętrznych zasobów, prywatnych ścieżek, danych dostępowych ani wyników kompilacji. Przed wykorzystaniem cudzego kodu ustal jego pochodzenie i warunki licencji.

## Jak ustalać zakres na podstawie materiału referencyjnego

- Użytkownik określa oczekiwane wrażenie i granice projektu. Samodzielnie odkrywaj, opisuj i nazywaj składające się na nie zjawiska. Nie wymagaj od użytkownika wiedzy o matematyce, fizyce, shaderach ani kodzie silnika.
- Traktuj przykłady jako wskazówki. W obrębie uzgodnionego zakresu szukaj również cech niewymienionych, w tym subtelnych zmian w czasie, współdziałania kilku efektów oraz momentów, w których spodziewana zmiana nie zachodzi.
- Zacznij od opisu własnymi słowami tego, co zmienia się na ekranie, gdzie i kiedy. Nazwę techniczną dodaj później. Zachowaj obserwację także wtedy, gdy nie znasz jej nazwy lub przyczyny. Nie dopisuj efektów tylko dlatego, że są typowe dla innych gier.
- Prowadź analizę w obu kierunkach. Sprawdź, co w aktywnym kodzie może wyjaśnić obraz, a następnie poszukaj w obrazie zachowań sugerowanych przez kod. Odróżniaj możliwość włączenia funkcji od jej faktycznego użycia w danej wersji. Różnice między instalacją i nagraniem dokumentuj jawnie.
- Zapisuj stabilne identyfikatory obserwacji w docs/migracja/04_WZORZEC_WIZUALNY.md. Odwołuj się do nich w planie i testach. Przy zmianie oceny dopisz nowy dowód. Unikaj wielokrotnego liczenia jednej obserwacji pod różnymi nazwami.
- Przy ocenie wyglądu pokaż użytkownikowi konkretne kadry lub ich numery i objaśnij różnicę prostym językiem. O preferencje pytaj tylko wtedy, gdy materiały pozostawiają rzeczywisty wybór. Wtedy przedstaw widoczne skutki wariantów.
- Wnioski o odczuciu sterowania wymagają danych o wejściu lub testu w grze. Z materiału wideo można ocenić widoczny przebieg zmian, a subiektywną zgodność powinien ocenić gracz.

## Dowody i ograniczenia

- Przy istotnym ustaleniu podaj ścieżkę względną, symbol lub klucz konfiguracji oraz wersję źródła, jeśli jest znana.
- Rozróżniaj fakty potwierdzone w kodzie, obserwacje z nagrania, hipotezy i braki danych. Do obserwacji dopisz numery plików lub klatek. Czas przybliżony wyraźnie oznacz. Przy hipotezie opisz sposób jej sprawdzenia.
- Sprawdzaj, które pliki rzeczywiście są ładowane. Jeśli kilka modów dostarcza ten sam plik, ustal aktywną wersję na podstawie profilu i reguł nadpisywania.
- Porównuj interfejsy, zależności i kolejność wywołań. Podobieństwo nazw nie wystarcza do potwierdzenia zgodności.
- Gdy brakuje źródeł, wskaż dokładnie, czego nie da się potwierdzić i które prace można kontynuować.
- Raportuj osobno liczbę znalezionych plików, klatek zbadanych automatycznie, obejrzanych w podglądzie i sprawdzonych w oryginalnej skali. Zaznacz, gdzie kompresja, eksport lub niska czytelność ograniczają wniosek.
- Podglądy lokalnych źródeł przetwarzaj w pamięci. Nie publikuj ich ani nie wysyłaj do usług zewnętrznych. W dokumentacji współdzielonej podawaj nazwy względne.

## Zmiany i weryfikacja

- Trzymaj się zakresu bieżącego etapu. Podczas audytu zapisuj tylko uzgodnioną dokumentację i wyniki weryfikacji w środowisku zdalnym i niezbędną konfigurację GitHub Actions.
- Przed implementacją ustal stan bazowy. Zapisz konfigurację, narzędzia, polecenie kompilacji, wynik i wcześniej występujące błędy.
- Dziel implementację na małe zmiany, które można niezależnie sprawdzić i wycofać. Unikaj pobocznych porządków i masowego formatowania.
- Po każdej istotnej zmianie uruchom odpowiednią kompilację i testy. Do porównań obrazu używaj powtarzalnej sceny i zapisuj ustawienia renderera, rozdzielczość oraz wersję kompilacji.
- Oddziel wynik kompilacji od wyniku uruchomienia i oceny wizualnej. Każdą pominiętą próbę oznacz jako niewykonaną i podaj przyczynę.
- Na zakończenie sprawdź różnice w Git, zaktualizuj stan prac i podsumuj zmienione pliki, wyniki testów, otwarte problemy oraz następny krok.
## GitHub i dostarczanie wersji testowych

- Pracuj w zdalnym środowisku roboczym lub przez interfejs GitHub. Na komputerze użytkownika nie twórz klonu, katalogu kompilacji ani kopii dokumentacji projektu.
- Bazą jest gałąź scope-axis w wybranym forku na GitHubie. Przy pierwszym uruchomieniu odczytaj jej aktualny SHA i utwórz z tego dokładnego commita zdalną gałąź feature/romeo-ads-optics. Jeśli już istnieje, sprawdź pochodzenie i kontynuuj od jej aktualnego stanu. Nie resetuj jej do bazy. Przy niejasnym pochodzeniu wstrzymaj zapisy.
- Zapisuj dokumentację i zmiany w małych commitach wyłącznie na tej gałęzi. Dozwolony jest zwykły push na tę gałąź. Nie zmieniaj scope-axis, gałęzi domyślnej ani ustawień repozytorium. Bez wymuszania push, scalania i publikowania wydań. W razie braku uprawnień podaj, czego brakuje.
- Kompiluj zdalnie w GitHub Actions. Najpierw zbadaj istniejące zadania, konfigurację Windows, zależności i sposób pakowania. Jeśli trzeba, przygotuj na gałęzi roboczej osobne zadanie z minimalnymi uprawnieniami, uruchamiane ręcznie lub po zmianach kodu na tej gałęzi. Unikaj uruchamiania kompilacji po edycji samej dokumentacji.
- Po udanej kompilacji przygotuj artefakt OGSR-<krótki-SHA>-<numer-uruchomienia>.zip. W katalogu głównym archiwum odtwórz układ względem katalogu gry na podstawie rzeczywistej instalacji lub potwierdzonego układu dystrybucji. Bez dodatkowego folderu nadrzędnego ani drugiego ZIP-a. Dołącz tylko wymagane pliki wykonawcze, biblioteki i potrzebne zmiany zasobów projektu. Wyklucz kod źródłowy, pliki pośrednie, logi, symbole debugowania i prywatne ustawienia.
- Sprawdź zawartość i ścieżki paczki przed udostępnieniem. Podaj link do artefaktu, SHA, wynik testów, pliki do zastąpienia i sposób przywrócenia poprzedniej wersji. Jeśli układ instalacji jest niepewny, oznacz paczkę jako niezweryfikowaną i nie pobieraj jej automatycznie.
- Jeśli dysponujesz lokalnym dostępem do komputera i wskazanym folderem odbiorczym, pobieraj tam tylko zweryfikowane ZIP-y dla właściwej gałęzi i commita. Unikaj duplikatów. Bez takiego dostępu podaj link i zaznacz, że plik pozostaje na GitHubie. Nie rozpakowuj do gry i nie zastępuj plików użytkownika.
