const { chromium } = require(process.env.CODEX_PRIMARY_RUNTIME_NODE_MODULES+"/playwright");
const assert = require("node:assert/strict");
const { pathToFileURL } = require("node:url");
const fs = require("node:fs");

(async () => {
    const browser = await chromium.launch({executablePath: process.env.POCKET_CHROMIUM, headless:true,
        args:["--no-sandbox","--autoplay-policy=no-user-gesture-required","--mute-audio"]});
    try {
        const page = await browser.newPage({viewport:{width:600,height:685}});
        const errors=[];
        await page.addInitScript(() => {
            window.scopeLocks = 0;
            window.labels = {upper:[],lower:[]};
            const fillRect = CanvasRenderingContext2D.prototype.fillRect;
            CanvasRenderingContext2D.prototype.fillRect = function(x, y, w, h) {
                if (!x && !y && w === this.canvas.width && h === this.canvas.height)
                    window.labels[this.canvas.id] = [];
                fillRect.call(this, x, y, w, h);
            };
            const fillText = CanvasRenderingContext2D.prototype.fillText;
            CanvasRenderingContext2D.prototype.fillText = function(text, ...args) {
                window.labels[this.canvas.id]?.push(text);
                if (text === "LOCK" && this.canvas.id === "upper") window.scopeLocks++;
                fillText.call(this, text, ...args);
            };
            const original = AudioContext.prototype.createScriptProcessor;
            AudioContext.prototype.createScriptProcessor = function(...args) {
                window.audioSamples=0;
                const node=original.apply(this,args);
                const desc = Object.getOwnPropertyDescriptor(ScriptProcessorNode.prototype,"onaudioprocess");
                Object.defineProperty(node,"onaudioprocess",{
                    set(handler) { desc.set.call(node,event=>{
                        handler(event);
                        const block=event.outputBuffer.getChannelData(0);
                        window.audioSamples+=block.reduce((n,v)=>n+(v!==0),0);
                    }); }
                });
                return node;
            };
        });
        page.on("pageerror",err=>errors.push(err.message));
        await page.goto(pathToFileURL(process.argv[2]).href);
        await page.waitForFunction(()=>document.querySelector("#state").textContent.includes("Toque em PLAY"));
        const out=process.argv[3];
        fs.mkdirSync(out,{recursive:true});
        async function tap(x,y) {
            const canvas=await page.locator("#lower").boundingBox();
            const [sx,sy]=[(x+0.5)*canvas.width/320,(y+0.5)*canvas.height/240];
            await page.mouse.move(canvas.x+sx,canvas.y+sy);
            await page.mouse.down();
            await page.waitForTimeout(25);
            await page.mouse.up();
            await page.waitForTimeout(75);
        }
        async function snap(name) {
            await page.locator(".console").screenshot({path:out+"/"+name+".png"});
        }
        const labels=()=>page.evaluate(()=>window.labels);
        const check=async (screen,label,expected=true)=>
            assert.equal((await labels())[screen].includes(label),expected,screen+" / "+label);
        const select=async ()=>{
            await page.getByRole("button",{name:/SELECT/}).click();
            await page.waitForTimeout(100);
        };
        const tab = async index => tap(19 + 34*index, 224);
        const qwerty = async value => {
            for (const char of value) {
                const rows=["qwertyuiop","asdfghjkl","zxcvbnm"];
                if (char===" ") { await tap(180,176); continue; }
                if (char==="2") { await tap(83,176); await tap(50,80); await tap(83,176); continue; }
                if (char!==char.toLowerCase()) await tap(27,176);
                const row=rows.findIndex(line=>line.includes(char.toLowerCase()));
                assert.ok(row>=0,"test keyboard character "+char);
                await tap(20+30*rows[row].indexOf(char.toLowerCase()),80+32*row);
                if (char!==char.toLowerCase()) await tap(27,176);
            }
        };
        await page.waitForFunction(()=>window.labels.lower.includes("C3"));
        await check("upper","MASTER");
        await select();
        await check("lower","MASTER");
        await snap("01-scope-swapped");
        await select();
        await check("upper","MASTER");
        await snap("01-play");
        await tap(215,39);
        await tap(28,173);
        await check("lower","PATTERN LENGTH");
        await check("lower","REPEAT");
        await tap(51,80);
        await check("lower","Events after the new end will be deleted.");
        await tap(170,141);
        await check("lower","16 STEPS");
        await tap(28,173);
        await tap(277,80);
        await check("lower","16 > 64 STEPS");
        await snap("02-pattern-length");
        await tap(170,174);
        await check("lower","64 STEPS");
        await tap(28,173);
        await check("lower","Events after the new end will be deleted.");
        await tap(170,205);
        await check("lower","64 STEPS");
        await tab(0);
        await tap(50,187);
        await page.waitForFunction(()=>window.audioSamples>100);
        await tab(6);
        await check("lower","MAJOR");
        await snap("02-chords");
        await tap(50,193);
        await check("upper","BUILD CHORDS");
        await tap(18,191);
        await tap(62,191);
        await tap(60,149);
        await tap(105,191);
        await check("upper","NOTES  3");
        await tap(207,150);
        await snap("03-build-chords");
        await tap(270,151);
        await tap(151,193);
        await check("lower","SHIFT");
        await qwerty("Wide");
        await tap(262,214);
        await tap(207,150);
        await select();
        await check("lower","BUILD CHORDS",false);
        await select();
        await tap(145,65);
        await check("lower","01 Wide");
        await snap("04-chord-performance");
        await tap(276,65);
        await tap(27,93);
        await tap(226,65);
        await check("lower","Y RESONANCE");
        await check("lower","HOLD",true);
        await tap(156,65);
        await tap(240,123);
        await snap("05-xy");
        await tap(275,64);
        await tab(7);
        await tap(162,65);
        await tap(162,65);
        await check("lower","01  P01  ×1");
        await check("lower","02  P01  ×1");
        await tap(55,66);
        await check("lower","MODE SONG");
        await snap("06-song");
        await tab(1);
        await tap(273,18);
        await check("lower","SAVE AS NEW");
        await snap("07-save-preset");
        await tap(120,83);
        assert.equal((await labels()).lower.filter(x=>x==="SAVE PRESET").length,1);
        await check("lower","NAME",false);
        await snap("07a-save-preset-keyboard");
        await tap(180,176);
        await qwerty("a");
        await tap(255,214);
        await tap(80,132);
        await check("lower","SAVE AS NEW",false);
        await page.getByRole("button",{name:"Próxima aba"}).click();
        await page.waitForTimeout(120);
        await tab(8);
        await check("lower","PROJECT MANAGER");
        await tap(54,158);
        await check("lower","PROJECTS");
        await tap(85,185);
        await check("lower","SHIFT");
        await qwerty(" Track 2");
        assert.equal((await labels()).lower.filter(x=>x==="SAVE PROJECT").length,1);
        await check("lower","NAME",false);
        await check("lower","Preset saved",false);
        await snap("08-save-project-keyboard");
        await tap(258,214);
        await check("lower","Midnight Circuit Track 2");
        await snap("09-projects");
        await tap(82,186);
        await check("lower","SHIFT",false);
        await tap(175,187);
        await check("lower","SHIFT");
        await qwerty(" Copy");
        await tap(256,215);
        await check("lower","Midnight Circuit Track 2 Copy");
        const saved=await page.evaluate(()=>Object.keys(localStorage).filter(k=>k.startsWith("smksynth-pocket-c2-")));
        assert.ok(saved.length>=3,"two projects plus preset persisted");
        await page.reload();
        await page.waitForFunction(()=>window.labels.lower.includes("C3"));
        await tab(8);
        await tap(62,156);
        await check("lower","Midnight Circuit Track 2");
        await check("lower","Midnight Circuit Track 2 Copy");
        await tap(80,133);
        await tap(98,159);
        await tab(6);
        await tap(155,192);
        await check("lower","01 Wide");
        await tab(8);
        await tap(54,158);
        // New songs replace the working document only after naming.
        await tap(26,186);
        await qwerty("Empty");
        await tap(246,214);
        await check("lower","Empty");
        await tab(6);
        await tap(155,192);
        await check("lower","01 Wide",false);
        assert.deepEqual(errors,[]);
        console.log("Chromium: pattern length and cancellation, scope swap, chords, XY, Song, save titles and independent Save As passed.");
    } finally { await browser.close(); }
})().catch(err=>{ console.error(err); process.exitCode=1; });
