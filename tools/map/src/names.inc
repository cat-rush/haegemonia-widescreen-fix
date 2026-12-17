// Name choices have their own random stream. Changing the naming style must
// never change the orbits or the resource layout of a seeded draft.
static int freshSeed() {
    static std::mt19937 session([] {
        LARGE_INTEGER now{};
        QueryPerformanceCounter(&now);
        return now.LowPart ^ GetCurrentProcessId() ^ GetTickCount();
    }());
    return (int)(session() & 0x7fffffffU);
}

static std::string roman(int n) {
    std::string out;
    for (auto [v,text]:{std::pair<int,const char*>{100,"C"},{90,"XC"},{50,"L"},{40,"XL"},
                        {10,"X"},{9,"IX"},{5,"V"},{4,"IV"},{1,"I"}})
        while (n>=v) {out+=text;n-=v;}
    return out;
}

static std::set<std::string> usedNames(Sec* root) {
    std::set<std::string> used;
    auto* ss=root?root->sub("Solar systems"):nullptr;
    if (ss) for (auto* s:ss->secs) {
        used.insert(lower(shortSys(s->name)));
        if (auto* ents=s->sub("Entities")) for (auto* e:ents->secs) {
            used.insert(lower(e->name));
            if (auto* nm=e->sub("Name")) used.insert(lower(nm->val("english")));
        }
    }
    return used;
}

static std::string suggestSystem(Sec* root, int seed, const std::string& avoid="") {
    static const char* stems[]={
        "Aster","Merope","Nereid","Lyron","Elara","Cygna","Aurelia","Carina","Atria","Vesper",
        "Meridian","Haven","New Dawn","Far Horizon","New Delphi","Elysium","Vespera","Arcadia",
        "Sarnath","Volkar","Tharion","Harkesh","Orradan","Eshara","Hessoun","Ishkar","Kaerith",
        "Khiirvan","Vahn'kor","Thranna","Zhoorask","Dhar'eth","Ghoran","Othraan","Kezhul","Ervash",
        "Veluna","Kosiri","Doravo","Ponara","Selkai","Ashoro","Loruna","Pheris","Tarossa","Lysaro",
        "Yurrin","Kelvara","Thoress","Seroni","Orravel","Helion","Rokhan","Vyrna","Kaross","Saorai"
    };
    auto used=usedNames(root);
    used.insert(lower(avoid));
    size_t first=(unsigned)seed%ARRAYSIZE(stems);
    for (int cycle=1;;++cycle) for (size_t i=0;i<ARRAYSIZE(stems);++i) {
        std::string name=stems[(first+i)%ARRAYSIZE(stems)];
        if (cycle>1) name+=" "+roman(cycle);
        if (!used.count(lower(name))) return name;
    }
}

struct WorldNames {
    enum Style { Automatic, Campaign, Named, Firestorm, Themed };
    std::string system, initials;
    std::set<std::string> used;
    std::map<int,std::string> moonPrefixes;
    std::vector<std::string> pool;
    std::mt19937 rng;
    int style;
    bool prime;

    WorldNames(Sec* root,const std::string& sys,int seed,int choice)
        :system(sys),used(usedNames(root)),rng((unsigned)seed^0x5f92c411u),style(choice) {
        used.insert(lower(sys));
        bool first=true;
        for (unsigned char c:sys) {
            if (first && isalpha(c)) initials+=(char)toupper(c);
            first=c==' ' || c=='-';
        }
        if (initials.empty()) initials="M";
        if (style==Automatic) {
            static const int styles[]={Campaign,Campaign,Campaign,Named,Named,Named,Firestorm,Themed};
            style=styles[rng()%ARRAYSIZE(styles)];
        }
        prime=style==Firestorm || (rng()&1);
        // One family per system, like Siege's hard consonants, Pioneers' softer
        // names, or the shared animal/myth theme on the Omir side of Duel.
        static const char* families[]={
            "Haerun Orghan Thaldran Kyrehn Bhaelor Tyrrath Veyrun Iltar Zhaerith Erghon Vaerda Ghaldor Thremor Nyrak Ulthar Dyrgha Helvarn Kheirath Maldrin Oroghan Sythra Rhaen Torghan Felrith",
            "Ollara Nubrilo Pritta Sorrin Drevuna Almadu Meroa Klaffo Dyranu Rokka Ginoru Amaris Omello Brika Aluno Lerussa Nestu Gredna Telora Kiravo Komei Vrillo Narua Frassa",
            "Tha'rahn Khor'ven Zeehru Mar'khan Yelith Hraal Viinor Se'naal Ghaarek Daen'ir Omekh Kariis Uk'shal Drennar Vey'sha Ereel Shan'orr Talrok Kreevan Qi'lar Hiruun Oth'ren Rhala Ewinah",
            "Valeria Calista Pelion Thetis Antara Eridane Ophira Arion Galena Corvin Mira Lenora Eudora Lysander Soteria Ithara Evora Pharos Cerys Althea Nysa Nerion Maia Tethra"
        };
        const char* themed[]={
            "Griffin Raven Manta Falcon Pegasus Osprey Orca Serpent Lyra Sphinx Kestrel Lynx Heron Draco Leviathan Nautilus Viper Scorpion Centaur Condor",
            "Aurora Twilight Equinox Daybreak Ember Midnight Tempest Zenith Dusk Horizon Sundown Solstice Frost Halo Dawn Comet Eclipse Glacier Mirage Nimbus"
        };
        std::istringstream words(style==Themed?themed[rng()%ARRAYSIZE(themed)]:families[rng()%ARRAYSIZE(families)]);
        for (std::string s;words>>s;) pool.push_back(s);
        std::shuffle(pool.begin(),pool.end(),rng);
    }

    std::string individual() {
        while (!pool.empty()) {
            auto s=pool.back(); pool.pop_back();
            if (used.insert(lower(s)).second) return s;
        }
        // Large or crowded maps can exhaust a themed list.
        static const char* onset[]={"Ael","Chor","Dra","Fael","Ghon","Haer","Ish","Khir","Lith","Myr","Nel","Oro","Pan","Rho","Sev","Tor","Ura","Venn","Yar","Zha"};
        static const char* ending[]={"ado","ahn","ara","arv","eth","ia","iel","ir","on","ora","oun","una","ys","zai","'kar","'ren"};
        for (int i=0;;i++) {
            std::string s=onset[rng()%ARRAYSIZE(onset)];
            s+=ending[rng()%ARRAYSIZE(ending)];
            if (i>=16) s+=" "+roman(i-14);
            if (used.insert(lower(s)).second) return s;
        }
    }

    std::string planet(int index) {
        if (style!=Campaign && style!=Firestorm) return individual();
        std::string suffix=index==0 && prime?"Prime":style==Firestorm?std::to_string(index+1):roman(index+1);
        auto s=system+" "+suffix;
        return used.insert(lower(s)).second?s:individual();
    }

    std::string moon(int parent,int ordinal) {
        if (style!=Campaign) return individual();
        // Alpha Two -> AT I, AT II. Fall back to A3 I when Two and Three collide.
        static const char* digits[]={"O","T","T","F","F","S","S","E","N","T"};
        std::string code=std::to_string(parent+1);
        std::string shortCode=!parent && prime?"P":parent<(int)ARRAYSIZE(digits)?digits[parent]:code;
        auto& prefix=moonPrefixes[parent];
        if (prefix.empty()) {
            for (const auto& candidate:{initials+shortCode,initials+code,system+" "+code}) {
                if (!used.count(lower(candidate+" I"))) {prefix=candidate; break;}
            }
        }
        std::string s=prefix+" "+roman(ordinal);
        if (!prefix.empty() && used.insert(lower(s)).second) return s;
        return individual();
    }
};
