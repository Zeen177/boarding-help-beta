const { chromium } = require('playwright');
(async () => {
  const b = await chromium.launch(); const errs = [];
  const mk = async (url, w=390, h=800) => { const p = await (await b.newContext({viewport:{width:w,height:h}})).newPage();
    p.on('pageerror', e => errs.push(url+' '+e.message)); p.on('console', m => m.type()==='error' && errs.push(url+' '+m.text())); await p.goto('http://localhost:8099'+url); return p; };
  const rider = await mk('/rider.html'), driver = await mk('/driver.html', 800, 900), ops = await mk('/ops.html', 800, 1400);
  await rider.waitForSelector('#eta:not(:empty)');
  await rider.screenshot({path:'shots/rider1.png'});
  await rider.click('#send');
  await driver.waitForSelector('text=I will stop', {timeout:5000});
  await driver.screenshot({path:'shots/driver1.png'});
  await driver.click('text=I will stop');
  await rider.waitForSelector('text=Driver will stop', {timeout:5000});
  await rider.screenshot({path:'shots/rider2.png'});
  await driver.click('text=Boarded');
  await rider.waitForSelector('text=Boarded', {timeout:5000});
  await rider.selectOption('#rate','5'); await rider.click('#sendfb');
  // task 2: bus full
  await rider.click('#again'); await rider.selectOption('#rider','2'); await rider.click('#send');
  await driver.waitForSelector('text=Bus full'); await driver.click('button.bad');
  await rider.waitForSelector('text=Moved to the next bus', {timeout:5000}).catch(()=>{});
  await rider.screenshot({path:'shots/rider3.png'});
  await driver.selectOption('#run','2'); await driver.waitForSelector('text=I will stop'); await driver.screenshot({path:'shots/driver2.png'});
  await ops.waitForTimeout(3500); await ops.screenshot({path:'shots/ops.png', fullPage:true});
  console.log('rider status:', await rider.textContent('#st'), '| errors:', JSON.stringify(errs));
  await b.close();
})();
